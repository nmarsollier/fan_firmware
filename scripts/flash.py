#!/usr/bin/env python3
"""Build, request download mode, confirm the ROM, then flash one ESP32-S3.

The normal path speaks the CSV PROTO01 protocol (handshake → identity check →
BOOTLOADER → ACK). The `--legacy` path targets a board still running the old JSON
protocol for the one-time first update, and validates identity in that protocol
too before requesting download mode.

Error recovery distinguishes two phases: a failure before identity validation is
fatal (a ROM response does not prove the device is a fan); only a missing ACK
after BOOTLOADER was sent is treated as "the board may already be in ROM" and
triggers the ROM probe.  `--download` is the explicit path for a board already in
ROM download mode.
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
import serial.tools.list_ports

from csv_proto import (PROTO_VERSION, DEVICE_TYPE_ACCESSORIES, DEVICE_ID_FAN,
                       LineError, read_line, parse_handshake)


class FlashError(Exception):
    """Identity/validation failure — fatal, do not fall through to ROM."""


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


def port_location(port):
    """Return the USB location (physical-identity metadata) of a serial port, or
    None when the platform does not expose it (F44)."""
    for p in serial.tools.list_ports.comports():
        if p.device == port:
            return p.location
    return None


def write_all(connection, data):
    n = connection.write(data)
    if n != len(data):
        raise FlashError("incomplete write (%d of %d bytes)" % (n, len(data)))


# ── CSV (PROTO01) path ────────────────────────────────────────────────


def send_bootloader_csv(port):
    with serial.Serial(port, baudrate=115200, timeout=0.1,
                       write_timeout=2, exclusive=True) as connection:
        connection.reset_input_buffer()

        # Handshake (ids 1 then 2 — increasing, per PROTO01 §7).
        write_all(connection, b"0,1,2\n")
        try:
            line = read_line(connection, time.monotonic() + 2)
        except (TimeoutError, serial.SerialException, OSError) as exc:
            raise FlashError("no handshake response — is a CSV fan on %s? (%s)"
                             % (port, exc))
        except LineError as exc:
            raise FlashError("handshake rejected: %s" % exc)

        try:
            h = parse_handshake(line, 1)
        except LineError as exc:
            raise FlashError("handshake rejected: %s" % exc)
        if h["result"] != 0:
            raise FlashError("handshake rejected: result %s" % h["result"])
        if h["proto"] != PROTO_VERSION:
            raise FlashError("handshake rejected: unexpected protocol %s" % h["proto"])
        if h["device_type"] != DEVICE_TYPE_ACCESSORIES or h["device_id"] != DEVICE_ID_FAN:
            raise FlashError("not a fan controller (device_type=%s device_id=%s)"
                             % (h["device_type"], h["device_id"]))

        # BOOTLOADER.  The ACK may be lost to the ~200 ms reboot, and the USB may
        # disconnect before it arrives (F43).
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

        # Identity check first: capabilities → device_type/device_id.
        cid = secrets.randbelow(0xFFFFFFFF) + 1
        caps_body = json.dumps({"type": "capabilities", "id": cid},
                               separators=(",", ":")).encode()
        write_all(connection, struct.pack("<I", len(caps_body)) + caps_body)
        deadline = time.monotonic() + 2
        try:
            while True:
                response = read_frame(connection, deadline)
                if not isinstance(response, dict):
                    raise FlashError("invalid capabilities response")
                if response.get("id") != cid:
                    continue
                if (response.get("device_type") != "accessories"
                        or response.get("device_id") != DEVICE_ID_FAN):
                    raise FlashError("not a fan controller (device_type=%s device_id=%s)"
                                     % (response.get("device_type"), response.get("device_id")))
                break
        except (TimeoutError, serial.SerialException, OSError):
            raise FlashError("no capabilities response — is a legacy fan on %s?" % port)

        # Bootloader.  The ACK may be lost to the reboot.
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


def wait_for_rom(original, original_location, timeout=15):
    # F44: physical-identity continuity.  `original_location` was captured BEFORE
    # any BOOTLOADER (in main), because the original port disappears as soon as
    # the board re-enumerates into the ROM.  A port name is not an identity — the
    # same name can be reused by a different device — so the location is
    # re-validated on every probe and again before the flasher is handed the port.
    # With --download and no location metadata, only the explicitly selected port
    # is ever probed: a different single port appearing is refused, not guessed.
    deadline = time.monotonic() + timeout
    last_error = "no USB serial port available"
    while time.monotonic() < deadline:
        ports = list_ports()
        if original_location is not None:
            # Continuity by location: exactly one candidate at the original
            # location, re-checked on every probe.
            if len(ports) > 1:
                raise FlashError("multiple USB serial ports appeared; refusing to guess")
            if not ports:
                time.sleep(min(0.25, max(0, deadline - time.monotonic())))
                continue
            port = ports[0]
            if port_location(port) != original_location:
                raise FlashError("a different USB device appeared (%s); refusing" % port)
        else:
            # Explicit --download without location: strictly the selected port.
            if original in ports:
                port = original
            elif ports:
                raise FlashError("a different USB device appeared (%s); refusing" % ports[0])
            else:
                time.sleep(min(0.25, max(0, deadline - time.monotonic())))
                continue
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            break
        try:
            ready, last_error = probe_rom(port, min(4, remaining))
            if ready:
                # Re-validate identity immediately before flashing, so a device
                # that just re-appeared under the same name is never flashed.
                if original_location is not None and port_location(port) != original_location:
                    raise FlashError("a different USB device appeared (%s); refusing" % port)
                return port
        except subprocess.TimeoutExpired:
            last_error = "ROM synchronization timed out on %s" % port
        time.sleep(min(0.25, max(0, deadline - time.monotonic())))
    raise FlashError("ESP32-S3 ROM did not respond. Close serial clients, or enter "
                     "download mode with BOOT/RESET and run make flash-download.\n"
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
    parser.add_argument("port", nargs="?", default=os.environ.get("PORT"))
    args = parser.parse_args(argv)
    try:
        if not args.enter_only:
            result = subprocess.call(["idf.py", "build"])
            if result:
                return result
        port = pick_port(args.port)
        # F44: capture the physical identity before any BOOTLOADER is sent — the
        # original port can disappear as soon as the board re-enumerates into the
        # ROM, so its location must already be known here.
        location = port_location(port)
        if location is None and not args.download:
            raise FlashError("cannot determine the USB location of %s; use "
                             "--download or make flash-download" % port)
        if not args.download:
            sender = send_bootloader_json if args.legacy else send_bootloader_csv
            try:
                sender(port)
            except FlashError as exc:
                # Identity not validated: abort, never treat a ROM as "the fan".
                print("flash: %s" % exc, file=sys.stderr)
                return 1
            except BootloaderSent as exc:
                # BOOTLOADER was sent to a validated fan; the ACK may be lost to
                # the reboot — only now is probing the ROM a valid recovery.
                print("bootloader ACK unavailable (%s); checking ROM" % exc, flush=True)
        port = wait_for_rom(port, location)
        print("ESP32-S3 ROM confirmed on %s" % port, flush=True)
        if args.enter_only:
            return 0
        result = subprocess.call(["idf.py", "-p", port, "flash"])
        if result == 0:
            print("flash completed", flush=True)
        return result
    except (FlashError, OSError) as exc:
        print("flash: %s" % exc, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
