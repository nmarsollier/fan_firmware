"""No-hardware unit tests for the shared PROTO01 CSV validation (F42).

Covers framing (LF/CRLF/NUL/CR/length/UTF-8), percent-decoding, handshake arity
and identity-field validation, strict numeric grammar and correlation.  Uses a
scripted in-memory connection, no serial hardware.
"""
import os
import sys
import time
import unittest

_SCRIPTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "scripts")
if _SCRIPTS not in sys.path:
    sys.path.insert(0, _SCRIPTS)

from csv_proto import (PROTO_VERSION, DEVICE_TYPE_ACCESSORIES, DEVICE_ID_FAN,
                       MAX_LINE, LineError, read_line, percent_decode,
                       decode_text_field, parse_handshake)


class FakeConnection:
    """A scripted byte-stream connection: read() pops one byte at a time."""

    def __init__(self, data=b""):
        self.buf = bytearray(data)
        self.written = bytearray()

    def read(self, n=1):
        if not self.buf:
            return b""
        data = bytes(self.buf[:n])
        del self.buf[:n]
        return data

    def write(self, data):
        self.written.extend(data)
        return len(data)


class TestReadLine(unittest.TestCase):
    def test_lf(self):
        c = FakeConnection(b"2,1,0\n")
        self.assertEqual(read_line(c, time.monotonic() + 1), "2,1,0")

    def test_crlf(self):
        c = FakeConnection(b"2,1,0\r\n")
        self.assertEqual(read_line(c, time.monotonic() + 1), "2,1,0")

    def test_embedded_nul(self):
        c = FakeConnection(b"2,1\x00,0\n")
        with self.assertRaises(LineError):
            read_line(c, time.monotonic() + 1)

    def test_extra_cr(self):
        c = FakeConnection(b"2,1,0\r\r\n")
        with self.assertRaises(LineError):
            read_line(c, time.monotonic() + 1)

    def test_cr_not_before_lf(self):
        c = FakeConnection(b"2,1\r0\n")
        with self.assertRaises(LineError):
            read_line(c, time.monotonic() + 1)

    def test_512_ok(self):
        # "3,1,0," is 6 bytes; 506 more = exactly 512 payload bytes.
        c = FakeConnection(b"3,1,0," + b"0" * 506 + b"\n")
        read_line(c, time.monotonic() + 1)  # no raise

    def test_513_rejected(self):
        c = FakeConnection(b"3,1,0," + b"0" * 507 + b"\n")
        with self.assertRaises(LineError):
            read_line(c, time.monotonic() + 1)

    def test_invalid_utf8(self):
        c = FakeConnection(b"2,\xff,0\n")
        with self.assertRaises(LineError):
            read_line(c, time.monotonic() + 1)

    def test_timeout(self):
        c = FakeConnection(b"")  # never completes
        with self.assertRaises(TimeoutError):
            read_line(c, time.monotonic() + 0.05)


class TestPercentDecode(unittest.TestCase):
    def test_plain(self):
        self.assertEqual(percent_decode("fan"), "fan")

    def test_comma(self):
        self.assertEqual(percent_decode("a%2Cb"), "a,b")

    def test_percent(self):
        self.assertEqual(percent_decode("a%25b"), "a%b")

    def test_lf_rejected(self):
        with self.assertRaises(LineError):
            percent_decode("a%0Ab")

    def test_unlisted_rejected(self):
        with self.assertRaises(LineError):
            percent_decode("a%41b")

    def test_truncated_rejected(self):
        with self.assertRaises(LineError):
            percent_decode("a%2")

    def test_control_rejected(self):
        with self.assertRaises(LineError):
            percent_decode("a\x01b")

    def test_field_bound(self):
        with self.assertRaises(LineError):
            decode_text_field("x" * 17, 16)


class TestParseHandshake(unittest.TestCase):
    def _ok(self):
        return "0,1,0,%d,1,fan,0.1.0,1234" % PROTO_VERSION

    def test_success(self):
        h = parse_handshake(self._ok(), 1)
        self.assertEqual(h["result"], 0)
        self.assertEqual(h["proto"], PROTO_VERSION)
        self.assertEqual(h["device_type"], DEVICE_TYPE_ACCESSORIES)
        self.assertEqual(h["device_id"], DEVICE_ID_FAN)
        self.assertEqual(h["firmware_version"], "0.1.0")
        self.assertEqual(h["boot_id"], 1234)

    def test_correlation_mismatch(self):
        with self.assertRaises(LineError):
            parse_handshake(self._ok(), 2)

    def test_wrong_cmd(self):
        with self.assertRaises(LineError):
            parse_handshake("1,1,0,%d,1,fan,0.1.0,1234" % PROTO_VERSION, 1)

    def test_incompatible_arity(self):
        h = parse_handshake("0,1,3,2", 1)
        self.assertEqual(h["result"], 3)
        self.assertEqual(h["proto"], 2)

    def test_incompatible_wrong_arity(self):
        with self.assertRaises(LineError):
            parse_handshake("0,1,3", 1)

    def test_error_result_three_fields(self):
        h = parse_handshake("0,1,1", 1)
        self.assertEqual(h["result"], 1)

    def test_error_result_wrong_arity(self):
        # A non-incompatible error (result=1) must have exactly 3 fields.
        with self.assertRaises(LineError):
            parse_handshake("0,1,1,2", 1)

    def test_success_wrong_arity(self):
        with self.assertRaises(LineError):
            parse_handshake("0,1,0,2,1,fan,0.1.0", 1)  # 7 fields

    def test_result_not_numeric(self):
        with self.assertRaises(LineError):
            parse_handshake("0,1,x,2,1,fan,0.1.0,1234", 1)

    def test_proto_not_numeric(self):
        with self.assertRaises(LineError):
            parse_handshake("0,1,0,x,1,fan,0.1.0,1234", 1)

    def test_boot_id_over_u32(self):
        with self.assertRaises(LineError):
            parse_handshake("0,1,0,%d,1,fan,0.1.0,4294967296" % PROTO_VERSION, 1)

    def test_boot_id_not_digit(self):
        with self.assertRaises(LineError):
            parse_handshake("0,1,0,%d,1,fan,0.1.0,12x" % PROTO_VERSION, 1)

    def test_boot_id_unicode_digit_rejected(self):
        # A Unicode digit passes str.isdigit() but is not uint32 grammar.
        with self.assertRaises(LineError):
            parse_handshake("0,1,0,%d,1,fan,0.1.0,12٣" % PROTO_VERSION, 1)

    def test_numeric_field_too_long(self):
        with self.assertRaises(LineError):
            parse_handshake("0,1,0,%d,1,fan,0.1.0,%s"
                            % (PROTO_VERSION, "9" * 25), 1)

    def test_empty_firmware_version(self):
        with self.assertRaises(LineError):
            parse_handshake("0,1,0,%d,1,fan,,1234" % PROTO_VERSION, 1)

    def test_valid_utf8_text_field(self):
        h = parse_handshake("0,1,0,%d,1,fan,café,1234" % PROTO_VERSION, 1)
        self.assertEqual(h["firmware_version"], "café")


if __name__ == "__main__":
    unittest.main()
