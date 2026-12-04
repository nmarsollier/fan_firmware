"""No-hardware unit tests for scripts/flash.py (F42/F44).

Covers strict handshake validation, the full `wait_for_rom` physical-identity
flow (not just a port-resolution helper), and the flashing entrypoint's capture
of the board location before any BOOTLOADER is sent.  Uses the in-memory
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
BOOTLOADER_ACK = b"7,2,0\n"


class _Port:
    def __init__(self, device, location):
        self.device = device
        self.location = location


class TestPortLocation(unittest.TestCase):
    def test_location_found(self):
        with mock.patch("serial.tools.list_ports.comports",
                        return_value=[_Port("/dev/cu.usbmodem1", "loc1")]):
            self.assertEqual(flash.port_location("/dev/cu.usbmodem1"), "loc1")

    def test_location_absent(self):
        with mock.patch("serial.tools.list_ports.comports", return_value=[]):
            self.assertIsNone(flash.port_location("/dev/cu.usbmodem1"))


class TestWaitForRom(unittest.TestCase):
    """Full `wait_for_rom` flow: physical-identity continuity is re-validated on
    every probe and immediately before flashing, and the explicit --download
    path strictly respects the selected port."""

    def test_original_rom_ready(self):
        with mock.patch("flash.list_ports", return_value=["/dev/a"]), \
             mock.patch("flash.port_location", return_value="loc1"), \
             mock.patch("flash.probe_rom", return_value=(True, "mac: 00:11")), \
             mock.patch("time.monotonic", return_value=0.0), \
             mock.patch("time.sleep"):
            self.assertEqual(flash.wait_for_rom("/dev/a", "loc1", timeout=1), "/dev/a")

    def test_reenumeration_finds_rom(self):
        ports = iter([["/dev/a"], ["/dev/b"]])
        probes = iter([(False, "still cdc"), (True, "mac: 00:11")])
        with mock.patch("flash.list_ports", side_effect=lambda: next(ports)), \
             mock.patch("flash.port_location", return_value="loc1"), \
             mock.patch("flash.probe_rom", side_effect=lambda p, t: next(probes)), \
             mock.patch("time.monotonic", return_value=0.0), \
             mock.patch("time.sleep"):
            self.assertEqual(flash.wait_for_rom("/dev/a", "loc1", timeout=5), "/dev/b")

    def test_transient_first_probe_failure(self):
        probes = iter([(False, "sync failed"), (True, "mac: 00:11")])
        with mock.patch("flash.list_ports", return_value=["/dev/a"]), \
             mock.patch("flash.port_location", return_value="loc1"), \
             mock.patch("flash.probe_rom", side_effect=lambda p, t: next(probes)), \
             mock.patch("time.monotonic", return_value=0.0), \
             mock.patch("time.sleep"):
            self.assertEqual(flash.wait_for_rom("/dev/a", "loc1", timeout=5), "/dev/a")

    def test_second_device_appears(self):
        with mock.patch("flash.list_ports", return_value=["/dev/a", "/dev/b"]), \
             mock.patch("flash.probe_rom") as probe, \
             mock.patch("time.monotonic", return_value=0.0):
            with self.assertRaises(flash.FlashError):
                flash.wait_for_rom("/dev/a", "loc1", timeout=1)
            probe.assert_not_called()

    def test_same_name_reused_different_location(self):
        # The same port name reappears at a different physical location — it is
        # a different device and must never be probed or flashed.
        with mock.patch("flash.list_ports", return_value=["/dev/a"]), \
             mock.patch("flash.port_location", return_value="loc2"), \
             mock.patch("flash.probe_rom") as probe, \
             mock.patch("time.monotonic", return_value=0.0):
            with self.assertRaises(flash.FlashError):
                flash.wait_for_rom("/dev/a", "loc1", timeout=1)
            probe.assert_not_called()

    def test_download_respects_selected_port(self):
        # Explicit --download without location: the selected port is probed.
        with mock.patch("flash.list_ports", return_value=["/dev/a"]), \
             mock.patch("flash.probe_rom", return_value=(True, "mac")), \
             mock.patch("time.monotonic", return_value=0.0), \
             mock.patch("time.sleep"):
            self.assertEqual(flash.wait_for_rom("/dev/a", None, timeout=1), "/dev/a")

    def test_download_refuses_other_port(self):
        # The explicitly-selected port disappeared and a different single port
        # appeared — it must not be guessed or probed.
        with mock.patch("flash.list_ports", return_value=["/dev/b"]), \
             mock.patch("flash.probe_rom") as probe, \
             mock.patch("time.monotonic", return_value=0.0):
            with self.assertRaises(flash.FlashError):
                flash.wait_for_rom("/dev/a", None, timeout=1)
            probe.assert_not_called()


class TestSendBootloaderCsv(unittest.TestCase):
    def _call(self, fake):
        with mock.patch("serial.Serial", return_value=fake):
            return flash.send_bootloader_csv("/dev/cu.usbmodem1")

    def test_happy_path(self):
        fake = FakeSerial(HANDSHAKE_OK + BOOTLOADER_ACK)
        self._call(fake)
        self.assertIn(b"0,1,2\n", fake.written)
        self.assertIn(b"7,2\n", fake.written)

    def test_rejects_wrong_device_id(self):
        fake = FakeSerial(b"0,1,0,2,1,eaf,0.1.0,1234\n")
        with self.assertRaises(flash.FlashError):
            self._call(fake)
        self.assertNotIn(b"7,2\n", fake.written)

    def test_rejects_wrong_device_type(self):
        fake = FakeSerial(b"0,1,0,2,0,fan,0.1.0,1234\n")
        with self.assertRaises(flash.FlashError):
            self._call(fake)
        self.assertNotIn(b"7,2\n", fake.written)

    def test_rejects_unexpected_proto(self):
        # A success handshake at an unexpected protocol version must not proceed.
        fake = FakeSerial(b"0,1,0,999,1,fan,0.1.0,1234\n")
        with self.assertRaises(flash.FlashError):
            self._call(fake)
        self.assertNotIn(b"7,2\n", fake.written)

    def test_rejects_incompatible_handshake(self):
        fake = FakeSerial(b"0,1,3,2\n")
        with self.assertRaises(flash.FlashError):
            self._call(fake)
        self.assertNotIn(b"7,2\n", fake.written)

    def test_rejects_handshake_error(self):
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
    def test_aborts_without_location(self):
        # The board location is captured before any BOOTLOADER; without it the
        # non-download path aborts and never contacts the device.
        with mock.patch("flash.subprocess.call", return_value=0), \
             mock.patch("flash.pick_port", return_value="/dev/a"), \
             mock.patch("flash.port_location", return_value=None), \
             mock.patch("flash.send_bootloader_csv") as sender, \
             mock.patch("flash.send_bootloader_json"):
            self.assertEqual(flash.main(["/dev/a"]), 1)
            sender.assert_not_called()


if __name__ == "__main__":
    unittest.main()
