#!/usr/bin/env python3
"""Build, request download mode, confirm the ROM, then flash one ESP32-S3.

D19: exactly one ESP32 is connected during flashing, and selecting the correct
firmware and hardware profile is entirely the operator's responsibility.  This
script does NOT verify the device identity, the installed firmware or that the
selected profile matches the board — it only performs the operations needed to
flash the connected board (port availability, protocol communication, entering
and detecting the ROM, and the build/flash results).

The normal path speaks CSV PROTO01 (handshake → BOOTLOADER → ACK), using the
handshake only to open the session so BOOTLOADER can be sent, never as identity
or authorization.  The `--legacy` path targets a board still running the old JSON
protocol (one-time first update).  `--download` targets a board already in ROM
download mode.

Port detection enumerates `/dev/cu.usbmodem*` (macOS).  Pass `PORT` to name a
specific device; it is used for the protocol (handshake/BOOTLOADER) and, when
still present, for the ROM probe — the ROM must appear as `/dev/cu.usbmodem*`.
"""
import argparse
import glob
import json
import os
import secrets
import struct
import subprocess
import sys
import time

import serial

from csv_proto import LineError, read_line, parse_handshake


class FlashError(Exception):
    """Operational failure — abort, do not fall through to ROM."""


class BootloaderSent(Exception):
    """BOOTLOADER was sent but its ACK was not received (the board may be in ROM)."""


def list_ports():
    return sorted(glob.glob("/dev/cu.usbmodem*"))


def pick_port(explicit=None):
    if explicit:
        return explicit
    ports = list_ports()
    if len(ports) != 1:
        raise FlashError("expected one USB serial port; found %s. Use PORT explicitly."
                         % (", ".join(ports) or "none"))
    return ports[0]


def write_all(connection, data):
    n = connection.write(data)
    if n != len(data):
        raise FlashError("incomplete write (%d of %d bytes)" % (n, len(data)))


# ── CSV (PROTO01) path ────────────────────────────────────────────────


def send_bootloader_csv(port):
    with serial.Serial(port, baudrate=115200, timeout=0.1,
                       write_timeout=2, exclusive=True) as connection:
        connection.reset_input_buffer()

        # Handshake (ids 1 then 2 — increasing, per PROTO01 §7).  It only opens
        # the session so BOOTLOADER can be sent; the identity fields are not used
        # to authorize flashing (D19).
        write_all(connection, b"0,1,2\n")
        try:
            line = read_line(connection, time.monotonic() + 2)
        except (TimeoutError, serial.SerialException, OSError) as exc:
            raise FlashError("no handshake response on %s (%s)" % (port, exc))
        except LineError as exc:
            raise FlashError("handshake rejected: %s" % exc)

        try:
            h = parse_handshake(line, 1)
        except LineError as exc:
            raise FlashError("handshake rejected: %s" % exc)
        if h["result"] != 0:
            raise FlashError("handshake rejected: result %s" % h["result"])

        # BOOTLOADER.  The ACK may be lost to the ~200 ms reboot, and the USB may
        # disconnect before it arrives.
        write_all(connection, b"7,2\n")
        try:
            parts = read_line(connection, time.monotonic() + 2).split(",")
        except (TimeoutError, serial.SerialException, OSError) as exc:
            raise BootloaderSent(str(exc))
        except LineError as exc:
            raise FlashError("bootloader rejected: %s" % exc)
        if len(parts) != 3 or parts[0] != "7" or parts[1] != "2" or parts[2] != "0":
            raise FlashError("bootloader rejected: %s" % ",".join(parts))
        print("bootloader command accepted", flush=True)


# ── legacy JSON path (first update from the pre-CSV firmware) ─────────


def read_frame(connection, deadline):
    def read_exact(size):
        data = bytearray()
        while len(data) < size and time.monotonic() < deadline:
            chunk = connection.read(size - len(data))
            data.extend(chunk)
        if len(data) != size:
            raise TimeoutError("no complete bootloader response")
        return bytes(data)

    size, = struct.unpack("<I", read_exact(4))
    if not 0 < size <= 2048:
        raise FlashError("invalid response frame length")
    return json.loads(read_exact(size))


def send_bootloader_json(port):
    with serial.Serial(port, baudrate=115200, timeout=0.1,
                       write_timeout=2, exclusive=True) as connection:
        connection.reset_input_buffer()

        # D19: no identity validation — send the bootloader action directly to
        # whatever JSON device answers (the operator selected the firmware).
        request_id = secrets.randbelow(0xFFFFFFFF) + 1
        session = secrets.token_hex(8)
        body = json.dumps({"proto": 2, "type": "action", "id": request_id,
                           "session": session, "target": "device",
                           "action": "bootloader"}, separators=(",", ":")).encode()
        write_all(connection, struct.pack("<I", len(body)) + body)
        deadline = time.monotonic() + 2
        try:
            while True:
                response = read_frame(connection, deadline)
                if not isinstance(response, dict):
                    raise FlashError("invalid bootloader response")
                if response.get("id") != request_id or response.get("session") != session:
                    continue
                if response.get("ok") is not True:
                    raise FlashError("bootloader rejected: %s" % response.get("error", response))
                if (response.get("proto") != 2 or response.get("type") != "action"
                        or not isinstance(response.get("data"), dict)
                        or response["data"].get("status") != "accepted"):
                    raise FlashError("unexpected bootloader response: %s" % response)
                print("bootloader command accepted", flush=True)
                return
        except (TimeoutError, serial.SerialException, OSError) as exc:
            raise BootloaderSent(str(exc))


# ── ROM detection and flashing ────────────────────────────────────────


def probe_rom(port, timeout):
    # No reset and no RAM stub: only synchronize with the ROM and read its MAC.
    result = subprocess.run(
        [sys.executable, "-m", "esptool", "--chip", "esp32s3", "--port", port,
         "--before", "no-reset", "--after", "no-reset", "--no-stub",
         "--connect-attempts", "1", "read-mac"],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=timeout)
    return result.returncode == 0, result.stdout.strip()


def wait_for_rom(explicit=None, timeout=15):
    # D19: the operator connects exactly one ESP32, so the ROM is simply the
    # single port that is (or appears) present.  No USB location or other physical
    # identity is checked.  When the operator named a port (`explicit`) it is
    # preferred while still present; after BOOTLOADER the board re-enumerates, so
    # the ROM is the single /dev/cu.usbmodem* port that appears.
    deadline = time.monotonic() + timeout
    last_error = "no USB serial port available"
    while time.monotonic() < deadline:
        ports = list_ports()
        if explicit is not None and explicit in ports:
            port = explicit
        elif len(ports) == 1:
            port = ports[0]
        elif len(ports) > 1:
            raise FlashError("multiple USB serial ports found (%s); connect exactly one ESP32"
                             % ", ".join(ports))
        else:
            port = None
        if port:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                break
            try:
                ready, last_error = probe_rom(port, min(4, remaining))
                if ready:
                    return port
            except subprocess.TimeoutExpired:
                last_error = "ROM synchronization timed out on %s" % port
        time.sleep(min(0.25, max(0, deadline - time.monotonic())))
    raise FlashError("ESP32-S3 ROM did not respond. Close serial clients, or enter "
                     "download mode with BOOT/RESET and run make flash-download PROFILE=<bft|stella>.\n"
                     + last_error)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--download", "-d", action="store_true",
                      help="board is already in download mode")
    mode.add_argument("--enter-only", action="store_true",
                      help="enter and verify download mode without building/flashing")
    mode.add_argument("--legacy", action="store_true",
                      help="board runs the old JSON protocol (one-time first update)")
    parser.add_argument("--profile", default=None, choices=("bft", "stella"),
                        help="hardware profile to build (bft|stella); required except --enter-only")
    parser.add_argument("port", nargs="?", default=os.environ.get("PORT"))
    args = parser.parse_args(argv)
    try:
        if not args.enter_only:
            if not args.profile:
                raise FlashError("--profile is required (bft|stella) to build and flash")
            result = subprocess.call(["idf.py", "-D", "FAN_PROFILE=" + args.profile, "build"])
            if result:
                return result
        port = pick_port(args.port)
        if not args.download:
            sender = send_bootloader_json if args.legacy else send_bootloader_csv
            try:
                sender(port)
            except FlashError as exc:
                print("flash: %s" % exc, file=sys.stderr)
                return 1
            except BootloaderSent as exc:
                print("bootloader ACK unavailable (%s); checking ROM" % exc, flush=True)
        port = wait_for_rom(port)
        print("ESP32-S3 ROM confirmed on %s" % port, flush=True)
        if args.enter_only:
            return 0
        result = subprocess.call(["idf.py", "-D", "FAN_PROFILE=" + args.profile, "-p", port, "flash"])
        if result == 0:
            print("flash completed", flush=True)
        return result
    except (FlashError, OSError) as exc:
        print("flash: %s" % exc, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
