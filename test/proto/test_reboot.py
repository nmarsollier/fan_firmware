"""FAN PROTO01 destructive CDC tests — RESET reboot, BOOTLOADER→ROM and the
RESET idempotency/BUSY replay.

These reboot the board (or leave it in ROM download mode) and are skipped unless
FAN_ALLOW_REBOOT=1 is set.  Each test opens its own connection and leaves the
board in a stable state for the next one: the RESET tests wait for the reboot to
complete, so they do not depend on pytest order.  BOOTLOADER is terminal (it
leaves the board in ROM), so a test that finds no CSV fan skips rather than
fails; recover the board with `make flash-download`.
"""
import os
import sys
import time

import pytest

_SCRIPTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "scripts")
if _SCRIPTS not in sys.path:
    sys.path.insert(0, _SCRIPTS)

import client
import flash

ALLOW = os.environ.get("FAN_ALLOW_REBOOT") == "1"
skip_reboot = pytest.mark.skipif(
    not ALLOW, reason="requires physical reboot; set FAN_ALLOW_REBOOT=1")


def _connect():
    ports = client.candidate_ports()
    assert len(ports) == 1, "expected one USB CDC port, found %s" % ports
    c = client.FanClient(ports[0])
    try:
        h = c.handshake()
    except (OSError, client.LineError):
        c.close()
        pytest.skip("no CSV fan on %s (board may be in ROM); recover with "
                    "make flash-download" % ports[0])
    if (h["result"] != 0 or h["proto"] != client.PROTO_VERSION
            or h["device_type"] != client.DEVICE_TYPE_ACCESSORIES
            or h["device_id"] != client.DEVICE_ID_FAN):
        c.close()
        pytest.skip("not a CSV fan controller: %r" % h)
    return c, h, ports[0]


def _result(line):
    return int(line.split(",")[2])


@skip_reboot
def test_reset_reboot_and_new_boot_id():
    c, h_before, _ = _connect()
    boot_before = h_before["boot_id"]
    assert _result(c.request(17)) == 0
    time.sleep(2)                       # the board reboots ~200 ms later
    try:
        c.close()
    except OSError:
        pass
    c2, h_after, _ = _connect()
    try:
        assert h_after["boot_id"] != boot_before
    finally:
        c2.close()


@skip_reboot
def test_busy_and_replay():
    c, _, _ = _connect()
    # First RESET (id 200) → scheduled, pending.
    c.send_line("17,200")
    assert c.read_line() == "17,200,0"
    # Replay (same id) → replays 0, no second timer (F45).
    c.send_line("17,200")
    assert c.read_line() == "17,200,0"
    # New id while the action is pending → BUSY (F45).
    c.send_line("17,201")
    assert c.read_line() == "17,201,20"
    c.close()
    # The scheduled RESET fires ~200 ms later; wait for the reboot so the next
    # test starts from a stable CSV board (order-independent).
    time.sleep(2)


@skip_reboot
def test_bootloader_ack_then_rom():
    c, _, port = _connect()
    # Capture the physical identity before BOOTLOADER, exactly as `make flash`
    # does (F44): the port disappears as soon as the board re-enumerates.
    location = flash.port_location(port)
    if location is None:
        c.close()
        pytest.skip("no USB location metadata; cannot verify ROM continuity")
    try:
        assert _result(c.request(7)) == 0
    finally:
        try:
            c.close()
        except OSError:
            pass
    # The board enters ROM download mode; verify the ROM actually appears (F45)
    # through the same continuity check the flashing script uses.
    rom_port = flash.wait_for_rom(port, location, timeout=15)
    assert rom_port
    # The board is now in ROM, not CSV: recover with `make flash-download`.
