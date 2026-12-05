"""FAN PROTO01 CDC suite — functional acceptance over a real board on USB.

Normal, non-destructive tests: handshake/identity, read commands, control
writes, framing/recovery, reconnect (mandatory new handshake) and RX isolation
between sessions.  Each test gets its own connection (the fixture is
function-scoped), so no exclusive connection is held while another test opens
the port.  The destructive RESET/BOOTLOADER cases live in test_reboot.py and are
skipped unless FAN_ALLOW_REBOOT=1.
"""
import os
import time

import pytest

import client


def _single_port():
    ports = client.candidate_ports()
    if len(ports) != 1:
        pytest.skip("expected one USB CDC port, found %s" % (ports or "none"))
    return ports[0]


@pytest.fixture
def fan():
    port = _single_port()
    c = client.FanClient(port)
    h = c.handshake()
    if (h["result"] != 0
            or h["device_type"] != client.DEVICE_TYPE_ACCESSORIES
            or h["device_id"] != client.DEVICE_ID_FAN):
        c.close()
        pytest.skip("not a fan controller: %r" % h)
    yield c
    c.close()


def parse(line):
    return line.split(",")


def result(line):
    return int(parse(line)[2])


def _expected_profile():
    """The hardware profile the board should be flashed with (FAN_PROFILE env),
    or None when unspecified.  An invalid value is an error, never silently
    ignored.  Used only by the acceptance tests, never during flashing."""
    profile = os.environ.get("FAN_PROFILE")
    if profile is not None and profile not in ("bft", "stella"):
        raise ValueError("FAN_PROFILE must be 'bft' or 'stella' (got %r)" % profile)
    return profile


# ── handshake / identity / session recovery ─────────────────────────

def test_handshake_identity(fan):
    h = fan.handshake()
    assert h["result"] == 0
    assert h["proto"] == client.PROTO_VERSION
    assert h["device_type"] == client.DEVICE_TYPE_ACCESSORIES
    assert h["device_id"] == client.DEVICE_ID_FAN


def test_handshake_incompatible_then_required_then_recover(fan):
    h = fan.handshake(proto=1)
    assert h["result"] == 3
    # After an incompatible handshake the session is revoked: a non-handshake
    # command is refused with HANDSHAKE_REQUIRED before a fresh handshake.
    assert result(fan.request(2)) == 2
    assert fan.handshake()["result"] == 0
    assert result(fan.request(2)) == 0


def test_reconnect_requires_new_handshake():
    # A fresh connection is a fresh session: the previous authorization does not
    # survive a disconnect (F45).
    port = _single_port()
    c = client.FanClient(port)
    try:
        assert c.handshake()["result"] == 0
        assert result(c.request(2)) == 0
    finally:
        c.close()
    c2 = client.FanClient(port)
    try:
        assert result(c2.request(2)) == 2   # HANDSHAKE_REQUIRED
        assert c2.handshake()["result"] == 0
        assert result(c2.request(2)) == 0
    finally:
        c2.close()


def test_rx_isolation_between_sessions():
    # A partial line left behind by one session must not leak into the next
    # session's byte stream (F45).
    port = _single_port()
    a = client.FanClient(port)
    a.serial.write(b"2,7")            # no LF
    time.sleep(0.1)
    a.close()
    b = client.FanClient(port)
    try:
        assert b.handshake()["result"] == 0
        assert result(b.request(2)) == 0
    finally:
        b.close()


# ── read commands ───────────────────────────────────────────────────

def test_capabilities(fan):
    parts = parse(fan.request(1))
    assert parts[0] == "1" and parts[2] == "0"
    name, speed_min, speed_max, rpm_min, rpm_max, flags = parts[3:]
    assert name == "FAN"
    assert int(speed_min) == 1 and int(speed_max) == 100
    assert int(rpm_min) == 450 and int(rpm_max) == 2200
    # rpm, reset and bootloader are always set; the mirror_sensor bit (1) varies
    # with the flashed profile (D18), so it is only checked when the expected
    # profile is given via FAN_PROFILE=bft|stella.
    assert int(flags) & 0b1101 == 0b1101
    assert int(flags) & ~0b1111 == 0
    expected = _expected_profile()
    if expected == "bft":
        assert int(flags) == 13
    elif expected == "stella":
        assert int(flags) == 15


def test_state(fan):
    parts = parse(fan.request(2))
    assert parts[0] == "2" and parts[2] == "0"
    assert len(parts) == 15  # 3 + 12 fields
    # Field order: boot_id=3, mode=4, power=5, speed=6, manual_speed=7, rpm=8,
    # mirror_valid=9, mirror_c=10, sensor_present=11, reset_reason=12,
    # config_rev=13, uptime_ms=14.
    assert parts[4] in ("0", "1", "2")   # mode
    assert parts[5] in ("0", "1")        # power
    assert int(parts[6]) <= 100          # speed
    assert int(parts[7]) <= 100          # manual_speed
    assert int(parts[8]) <= 2200         # rpm
    assert parts[9] in ("0", "1")        # mirror_valid
    assert parts[11] in ("0", "1")       # sensor_present
    assert int(parts[13]) >= 0           # config_rev
    if _expected_profile() == "bft":
        # BFT has no sensor: presence and validity are always 0, and mirror_c is
        # the fixed placeholder (D18).
        assert parts[9] == "0"
        assert parts[10] == "0.00"
        assert parts[11] == "0"


def test_config_get(fan):
    parts = parse(fan.request(3))
    assert parts[0] == "3" and parts[2] == "0"
    assert int(parts[3]) >= 0


# ── control writes (restore AUTO afterwards) ────────────────────────

def test_mode_roundtrip(fan):
    try:
        for mode in (0, 1, 2):
            assert result(fan.request(4, mode)) == 0
            assert parse(fan.request(2))[4] == str(mode)
    finally:
        result(fan.request(4, 1))  # back to AUTO


def test_mode_enum_rejected(fan):
    assert result(fan.request(4, 5)) == 1


def test_speed_roundtrip(fan):
    try:
        assert result(fan.request(4, 2)) == 0  # manual
        assert result(fan.request(5, 80)) == 0
        assert parse(fan.request(2))[7] == "80"
    finally:
        result(fan.request(4, 1))  # back to AUTO


def test_speed_range_rejected(fan):
    assert result(fan.request(5, 0)) == 18
    assert result(fan.request(5, 101)) == 18


def test_speed_bounds_valid(fan):
    """The full user-speed range (1..100) is accepted (F45)."""
    try:
        assert result(fan.request(4, 2)) == 0  # manual
        for speed in (1, 100):
            assert result(fan.request(5, speed)) == 0
            assert parse(fan.request(2))[7] == str(speed)
    finally:
        result(fan.request(4, 1))  # back to AUTO


# ── malformed / framing / recovery ──────────────────────────────────

def test_malformed_line_sentinel(fan):
    fan.send_line("not-a-command")
    assert fan.read_line() == "0,0,1"


def test_oversize_line_sentinel(fan):
    fan.send_line("2," + "9" * 600)
    assert fan.read_line() == "0,0,1"


def test_recovery_after_malformed(fan):
    fan.send_line("2,99999,bogus")  # recoverable cmd/id → correlated INVALID_REQUEST
    fan.read_line()
    assert result(fan.request(2)) == 0


def test_fragmented_line(fan):
    """A line split across two writes is reassembled by the firmware (F45)."""
    fan.serial.write(b"2,98")
    fan.serial.write(b"\n")
    line = fan.read_line()
    parts = line.split(",")
    assert parts[0] == "2" and parts[1] == "98" and parts[2] == "0"


def test_multiple_lines_one_write(fan):
    """Several complete lines in one write are drained in order (F45)."""
    fan.serial.write(b"3,97\n3,96\n")
    assert fan.read_line().split(",")[1] == "97"
    assert fan.read_line().split(",")[1] == "96"


def test_abandoned_partial_line(fan):
    """A partial line idle past the 1 s window is abandoned; its continuation is
    discarded up to LF, never executed as a command (PROTO01 §10.1/§12)."""
    fan.serial.write(b"1")            # partial "1" (would join "3,95" → "13,95")
    time.sleep(1.5)                   # past the stuck window
    fan.serial.write(b"3,95\n")       # continuation: discarded, not executed
    # The discarded line produced no response; a fresh command works.
    assert result(fan.request(2)) == 0
