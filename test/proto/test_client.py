"""No-hardware tests for the FanClient public API (F45).

Exercises handshake, request correlation, read_line and the short-write failure
path against an in-memory serial device, without a board.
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

import client
from fakes import FakeSerial, PartialWriteSerial

HANDSHAKE_OK = b"0,1,0,2,1,fan,0.1.0,1234\n"
STATE_OK = b"2,1,0,1234,1,1,100,100,2200,1,22.50,1,0,0,0\n"


class TestFanClient(unittest.TestCase):
    def _client(self, fake):
        with mock.patch("serial.Serial", return_value=fake):
            return client.FanClient("/dev/cu.usbmodem1")

    def test_handshake(self):
        c = self._client(FakeSerial(HANDSHAKE_OK))
        h = c.handshake()
        self.assertEqual(h["result"], 0)
        self.assertEqual(h["device_id"], client.DEVICE_ID_FAN)
        c.close()

    def test_request_correlation(self):
        c = self._client(FakeSerial(STATE_OK))
        line = c.request(2)
        self.assertEqual(line.split(",")[:3], ["2", "1", "0"])

    def test_request_correlation_mismatch(self):
        c = self._client(FakeSerial(b"2,99,0\n"))
        with self.assertRaises(IOError):
            c.request(2)

    def test_read_line(self):
        c = self._client(FakeSerial(b"17,1,0\n"))
        self.assertEqual(c.read_line(), "17,1,0")

    def test_partial_write(self):
        c = self._client(PartialWriteSerial(HANDSHAKE_OK, limit=1))
        with self.assertRaises(IOError):
            c.send_line("0,1,2")


if __name__ == "__main__":
    unittest.main()
