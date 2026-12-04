"""Shared no-hardware test doubles for the fan firmware Python tooling.

`FakeSerial` mimics the small surface of `serial.Serial` that the flashing
script and the CDC client use (`read`, `write`, `reset_input_buffer`, `close`
and the context-manager protocol), so the F42/F44 validation is exercised
without a serial port or a board.
"""
import time

import serial


class FakeSerial:
    """An in-memory serial device: `read` drains a scripted inbound buffer (and
    sleeps briefly when empty, like a real port read timeout), `write` records
    outbound bytes and returns the full count."""

    def __init__(self, rx=b""):
        self.rx = bytearray(rx)
        self.written = bytearray()
        self.closed = False

    def read(self, n=1):
        if self.closed:
            raise serial.SerialException("port closed")
        if not self.rx:
            time.sleep(0.005)
            return b""
        data = bytes(self.rx[:n])
        del self.rx[:n]
        return data

    def write(self, data):
        if self.closed:
            raise serial.SerialException("port closed")
        self.written.extend(data)
        return len(data)

    def reset_input_buffer(self):
        pass

    def close(self):
        self.closed = True

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()
        return False


class PartialWriteSerial(FakeSerial):
    """A device whose `write` accepts at most `limit` bytes per call (a short
    write, which the tooling must treat as a transport failure)."""

    def __init__(self, rx=b"", limit=1):
        super().__init__(rx)
        self.limit = limit

    def write(self, data):
        n = min(self.limit, len(data))
        self.written.extend(data[:n])
        return n


class DisconnectingSerial(FakeSerial):
    """Provides any scripted inbound bytes, then raises SerialException (an
    unplug) once the buffer is exhausted."""

    def read(self, n=1):
        if self.rx:
            data = bytes(self.rx[:n])
            del self.rx[:n]
            return data
        raise serial.SerialException("device disconnected")
