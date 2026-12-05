"""No-hardware unit tests for scripts/flash.py (F42 + D19).

Covers the CSV flashing flow (handshake → BOOTLOADER → ACK), the ROM wait, and
the build/flash profile propagation.  Per D19, the script does NOT verify device
identity or firmware compatibility: any CSV device that answers the handshake is
flashed, and the ROM is simply the single connected port.  Uses the in-memory
serial/port doubles from fakes.py; no board or serial port is required.
"""
import os
import sys
import unittest
from unittest import mock

_SCRIPTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "scripts")
_HERE = os.path.dirname(os.path.abspath(__file__))
for p in (_SCRIPTS, _HERE):
    if p not in sys.path:
        sys.path.insert(0, p)

import flash
from fakes import FakeSerial, PartialWriteSerial, DisconnectingSerial

HANDSHAKE_OK = b"0,1,0,2,1,fan,0.1.0,1234\n"
HANDSHAKE_OTHER_DEVICE = b"0,1,0,2,0,eaf,9.9.9,7\n"   # a mount/eaf, not a fan
BOOTLOADER_ACK = b"7,2,0\n"


class TestWaitForRom(unittest.TestCase):
    """D19: wait_for_rom() just probes the single connected port, with no physical
    identity or location check."""

    def test_single_port_rom_ready(self):
        with mock.patch("flash.list_ports", return_value=["/dev/a"]), \
             mock.patch("flash.probe_rom", return_value=(True, "mac: 00:11")), \
             mock.patch("time.monotonic", return_value=0.0), \
             mock.patch("time.sleep"):
            self.assertEqual(flash.wait_for_rom(timeout=1), "/dev/a")

    def test_explicit_port_preferred(self):
        # The operator-named port is probed even when it is the listed port.
        with mock.patch("flash.list_ports", return_value=["/dev/a"]), \
             mock.patch("flash.probe_rom", return_value=(True, "mac: 00:11")), \
             mock.patch("time.monotonic", return_value=0.0), \
             mock.patch("time.sleep"):
            self.assertEqual(flash.wait_for_rom(explicit="/dev/a", timeout=1), "/dev/a")

    def test_reenumeration_finds_rom(self):
        ports = iter([["/dev/a"], ["/dev/b"]])
        probes = iter([(False, "still cdc"), (True, "mac: 00:11")])
        with mock.patch("flash.list_ports", side_effect=lambda: next(ports)), \
             mock.patch("flash.probe_rom", side_effect=lambda p, t: next(probes)), \
             mock.patch("time.monotonic", return_value=0.0), \
             mock.patch("time.sleep"):
            self.assertEqual(flash.wait_for_rom(timeout=5), "/dev/b")

    def test_transient_probe_failure(self):
        probes = iter([(False, "sync failed"), (True, "mac: 00:11")])
        with mock.patch("flash.list_ports", return_value=["/dev/a"]), \
             mock.patch("flash.probe_rom", side_effect=lambda p, t: next(probes)), \
             mock.patch("time.monotonic", return_value=0.0), \
             mock.patch("time.sleep"):
            self.assertEqual(flash.wait_for_rom(timeout=5), "/dev/a")

    def test_multiple_ports_abort(self):
        with mock.patch("flash.list_ports", return_value=["/dev/a", "/dev/b"]), \
             mock.patch("flash.probe_rom") as probe, \
             mock.patch("time.monotonic", return_value=0.0):
            with self.assertRaises(flash.FlashError):
                flash.wait_for_rom(timeout=1)
            probe.assert_not_called()

    def test_timeout(self):
        t = iter([0.0, 20.0])
        with mock.patch("flash.list_ports", return_value=[]), \
             mock.patch("time.monotonic", side_effect=lambda: next(t)), \
             mock.patch("time.sleep"):
            with self.assertRaises(flash.FlashError):
                flash.wait_for_rom(timeout=15)


class TestSendBootloaderCsv(unittest.TestCase):
    def _call(self, fake):
        with mock.patch("serial.Serial", return_value=fake):
            return flash.send_bootloader_csv("/dev/cu.usbmodem1")

    def test_happy_path(self):
        fake = FakeSerial(HANDSHAKE_OK + BOOTLOADER_ACK)
        self._call(fake)
        self.assertIn(b"0,1,2\n", fake.written)
        self.assertIn(b"7,2\n", fake.written)

    def test_any_device_flashed(self):
        # D19: the identity fields are not used to authorize flashing — a mount/
        # EAF handshake is flashed exactly like a fan's.
        fake = FakeSerial(HANDSHAKE_OTHER_DEVICE + BOOTLOADER_ACK)
        self._call(fake)
        self.assertIn(b"7,2\n", fake.written)

    def test_incompatible_handshake_rejected(self):
        fake = FakeSerial(b"0,1,3,2\n")
        with self.assertRaises(flash.FlashError):
            self._call(fake)
        self.assertNotIn(b"7,2\n", fake.written)

    def test_handshake_error_rejected(self):
        fake = FakeSerial(b"0,1,1\n")
        with self.assertRaises(flash.FlashError):
            self._call(fake)
        self.assertNotIn(b"7,2\n", fake.written)

    def test_handshake_disconnect(self):
        fake = DisconnectingSerial(b"")
        with self.assertRaises(flash.FlashError):
            self._call(fake)

    def test_disconnect_during_ack(self):
        fake = DisconnectingSerial(HANDSHAKE_OK)
        with self.assertRaises(flash.BootloaderSent):
            self._call(fake)
        self.assertIn(b"7,2\n", fake.written)

    def test_timeout_during_ack(self):
        fake = FakeSerial(HANDSHAKE_OK)
        with self.assertRaises(flash.BootloaderSent):
            self._call(fake)
        self.assertIn(b"7,2\n", fake.written)

    def test_partial_write(self):
        fake = PartialWriteSerial(HANDSHAKE_OK + BOOTLOADER_ACK, limit=1)
        with self.assertRaises(flash.FlashError):
            self._call(fake)


class TestMain(unittest.TestCase):
    def test_missing_profile_rejected(self):
        with mock.patch("flash.subprocess.call") as call:
            self.assertEqual(flash.main(["/dev/a"]), 1)
            call.assert_not_called()

    def test_invalid_profile_rejected(self):
        with self.assertRaises(SystemExit):
            flash.main(["--profile", "standard", "/dev/a"])

    def test_build_and_flash_propagate_profile(self):
        calls = []
        with mock.patch("flash.subprocess.call",
                        side_effect=lambda argv: (calls.append(list(argv)), 0)[1]), \
             mock.patch("flash.pick_port", return_value="/dev/a"), \
             mock.patch("flash.send_bootloader_csv"), \
             mock.patch("flash.wait_for_rom", return_value="/dev/a"):
            self.assertEqual(flash.main(["--profile", "stella", "/dev/a"]), 0)
        self.assertEqual(calls[0], ["idf.py", "-D", "FAN_PROFILE=stella", "build"])
        self.assertEqual(calls[1], ["idf.py", "-D", "FAN_PROFILE=stella", "-p", "/dev/a", "flash"])


if __name__ == "__main__":
    unittest.main()
