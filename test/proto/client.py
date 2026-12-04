"""Minimal CSV (PROTO01) serial client for the fan CDC suite.

Talks the positional CSV line protocol (one message per LF-terminated line) over
USB CDC-ACM.  Framing and validation are shared with the flashing script via
scripts/csv_proto.py.
"""
import glob
import os
import sys
import time

import serial

_SCRIPTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "scripts")
if _SCRIPTS not in sys.path:
    sys.path.insert(0, _SCRIPTS)

from csv_proto import (PROTO_VERSION, DEVICE_TYPE_ACCESSORIES, DEVICE_ID_FAN,
                       MAX_LINE, LineError, read_line, parse_handshake)


def candidate_ports():
    return sorted(glob.glob("/dev/cu.usbmodem*") + glob.glob("/dev/ttyACM*"))


class FanClient:
    def __init__(self, port):
        self.serial = serial.Serial(port, baudrate=115200, timeout=0.1,
                                    write_timeout=2, exclusive=True)
        self.serial.reset_input_buffer()
        self.next_id = 0

    def close(self):
        self.serial.close()

    def _new_id(self):
        self.next_id += 1
        return self.next_id

    def send_line(self, line):
        data = (line + "\n").encode()
        n = self.serial.write(data)
        if n != len(data):
            raise IOError("partial write (%d of %d bytes)" % (n, len(data)))

    def read_line(self, timeout=2):
        """Read one response line, bounded by `timeout` seconds (F45)."""
        return read_line(self.serial, time.monotonic() + timeout)

    def request(self, cmd, *args):
        """Send "<cmd>,<id>[,<args>]" and return the raw response line, correlated
        by both command and id (F46)."""
        rid = self._new_id()
        fields = [str(cmd), str(rid)] + [str(a) for a in args]
        self.send_line(",".join(fields))
        line = read_line(self.serial, time.monotonic() + 2)
        parts = line.split(",")
        if len(parts) < 2 or parts[0] != str(cmd) or parts[1] != str(rid):
            raise IOError("response correlation mismatch: %r" % line)
        return line

    def handshake(self, proto=PROTO_VERSION):
        rid = self._new_id()
        self.send_line("0,%d,%d" % (rid, proto))
        line = read_line(self.serial, time.monotonic() + 2)
        return parse_handshake(line, rid)
