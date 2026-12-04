"""Shared PROTO01 CSV line parsing and validation for the fan firmware tooling.

Implements the wire grammar consistently for the flashing script and the CDC
test client: one LF-terminated line, at most 512 bytes of payload (excluding the
LF and an optional single CR), CRLF tolerated, strict rejection of NUL and of
extra/intermediate CR, and percent-decoding of the reserved escapes.
"""

import time

PROTO_VERSION = 2
DEVICE_TYPE_ACCESSORIES = "1"
DEVICE_ID_FAN = "fan"
MAX_LINE = 512

TEXT_MAX_NAME = 16
TEXT_MAX_DEVICE_ID = 16
TEXT_MAX_FIRMWARE_VERSION = 32

U32_MAX = 0xFFFFFFFF
CSV_MAX_NUM = 24  # PROTO_CSV_MAX_NUM — max characters in a numeric field

PROTO_RESULT_OK = 0
PROTO_RESULT_INCOMPATIBLE_PROTOCOL = 3


class LineError(Exception):
    """A received line violated the PROTO01 framing/validation rules."""


def _parse_u32(field, what):
    """Parse a strict ASCII uint32 field (no sign, no whitespace, no Unicode
    digits, bounded by CSV_MAX_NUM and U32_MAX) — the host mirror of
    proto_csv_field_u32.  Raises LineError on any violation, so a malformed
    numeric never escapes as a ValueError."""
    if (not field or len(field) > CSV_MAX_NUM
            or not all("0" <= c <= "9" for c in field)):
        raise LineError("%s not uint32: %r" % (what, field))
    value = int(field)
    if value > U32_MAX:
        raise LineError("%s exceeds uint32: %r" % (what, field))
    return value


def percent_decode(field):
    """Decode a text field.  Only the two non-control escapes (%2C, %25) are
    accepted; %0A/%0D and anything else decode to control bytes that these text
    fields never permit, so they are rejected.  Raw control bytes and NUL are
    rejected too."""
    out = []
    i = 0
    while i < len(field):
        c = field[i]
        if c == "%":
            if i + 2 >= len(field):
                raise LineError("truncated percent escape")
            pair = field[i + 1:i + 3]
            try:
                v = int(pair, 16)
            except ValueError:
                raise LineError("invalid percent escape %%%s" % pair)
            if v == 0x2C:
                out.append(",")
            elif v == 0x25:
                out.append("%")
            else:
                raise LineError("disallowed percent escape %%%02X" % v)
            i += 3
        else:
            o = ord(c)
            if o < 0x20 or o == 0x7F:
                raise LineError("control byte in text field")
            out.append(c)
            i += 1
    return "".join(out)


def decode_text_field(field, max_decoded):
    """Percent-decode and bound a text field, returning the decoded string."""
    decoded = percent_decode(field)
    if len(decoded.encode("utf-8")) > max_decoded:
        raise LineError("text field exceeds %d bytes" % max_decoded)
    return decoded


def read_line(connection, deadline, max_line=MAX_LINE):
    """Read one LF-terminated line, bounded by `deadline` and `max_line`.
    Tolerates a single CR immediately before LF (CRLF); rejects an embedded NUL,
    an extra CR, a CR not followed by LF, an over-long line, and a payload that
    is not valid UTF-8."""
    payload = bytearray()
    saw_cr = False
    while time.monotonic() < deadline:
        b = connection.read(1)
        if not b:
            continue
        if b == b"\x00":
            raise LineError("embedded NUL in line")
        if b == b"\n":
            try:
                return payload.decode("utf-8")
            except UnicodeDecodeError:
                raise LineError("invalid UTF-8 in line")
        if b == b"\r":
            if saw_cr:
                raise LineError("extra CR in line")
            saw_cr = True
            continue
        if saw_cr:
            raise LineError("CR not followed by LF")
        payload.extend(b)
        if len(payload) > max_line:
            raise LineError("line exceeds %d bytes" % max_line)
    raise TimeoutError("no complete line")


def parse_handshake(line, expect_id):
    """Parse and validate a handshake response, enforcing the exact arity for
    success (8 fields), an incompatible protocol (4 fields) and any other error
    (3 fields), plus the strict uint32 grammar for numeric fields.  Returns a
    dict; raises LineError on any violation."""
    parts = line.split(",")
    if len(parts) < 3 or parts[0] != "0" or parts[1] != str(expect_id):
        raise LineError("handshake correlation mismatch: %r" % line)

    result = _parse_u32(parts[2], "handshake result")

    if result == PROTO_RESULT_INCOMPATIBLE_PROTOCOL:
        # Incompatible protocol: 0,<id>,3,<proto> (exactly 4 fields).
        if len(parts) != 4:
            raise LineError("handshake incompatible arity: %r" % line)
        return {"result": result, "proto": _parse_u32(parts[3], "handshake proto")}

    if result != PROTO_RESULT_OK:
        # Any other error: 0,<id>,<result> (exactly 3 fields).
        if len(parts) != 3:
            raise LineError("handshake error arity: %r" % line)
        return {"result": result}

    # Success: 0,<id>,0,<proto>,<device_type>,<device_id>,<fw>,<boot_id> (8 fields).
    if len(parts) != 8:
        raise LineError("handshake success arity: %r" % line)

    proto = _parse_u32(parts[3], "handshake proto")
    device_type = decode_text_field(parts[4], TEXT_MAX_DEVICE_ID)
    device_id = decode_text_field(parts[5], TEXT_MAX_DEVICE_ID)
    firmware_version = decode_text_field(parts[6], TEXT_MAX_FIRMWARE_VERSION)
    if not firmware_version:
        raise LineError("empty firmware_version")
    boot_id = _parse_u32(parts[7], "boot_id")

    return {
        "result": PROTO_RESULT_OK,
        "proto": proto,
        "device_type": device_type,
        "device_id": device_id,
        "firmware_version": firmware_version,
        "boot_id": boot_id,
    }
