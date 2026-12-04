# Fan protocol tests (Python)

Two independent layers:

- **No-hardware unit tests** — `test_csv_proto.py`, `test_flash.py`,
  `test_client.py`. They run against in-memory serial/port doubles (no board, no
  serial port) and cover the strict PROTO01 validation (F42), the flashing
  script's physical-identity continuity (F44) and the CDC client API (F45).
- **CDC acceptance suite** — `test_fan.py` (normal) and `test_reboot.py`
  (destructive). They exercise the real board over USB CDC-ACM.

## Requirements

```sh
python3 -m pip install pyserial pytest
```

## No-hardware tests (always runnable)

```sh
cd test/proto
python3 -m pytest -q test_csv_proto.py test_flash.py test_client.py
```

These use `fakes.py` (`FakeSerial`, `PartialWriteSerial`, `DisconnectingSerial`)
and `unittest.mock`, so no dependencies beyond `pyserial` and `pytest` are
introduced.

## CDC suite (needs one fan board)

```sh
cd test/proto
python3 -m pytest -q test_fan.py      # normal, non-destructive
```

`test_fan.py` auto-detects a single `/dev/cu.usbmodem*` (macOS) or `/dev/ttyACM*`
(Linux) port and validates identity via the handshake.  It **skips** when there
are zero or several ports, or when the device answers something other than
`device_type=1, device_id=fan` — never mistaking another device for the fan.
Each test opens and closes its own connection (the fixture is function-scoped),
so a test that opens its own connection (reconnect, RX isolation) never contends
with a shared exclusive fixture.

Covered: handshake + identity, incompatible-protocol revocation, reconnect with a
mandatory fresh handshake, RX-data isolation between sessions, the read commands
(CAPABILITIES/STATE/CONFIG_GET), MODE/SPEED round-trips, SPEED `1`/`100` bounds
and `0`/`101` rejection, malformed/fragmented/multi-line/oversized lines and
recovery.

## Destructive tests (RESET / BOOTLOADER)

`test_reboot.py` reboots the board (or leaves it in ROM download mode) and is
**skipped unless `FAN_ALLOW_REBOOT=1` is set**.  It asserts exactly one port
(rejecting an ambiguous selection) and opens its own connections.

```sh
cd test/proto
FAN_ALLOW_REBOOT=1 python3 -m pytest -q test_reboot.py::test_reset_reboot_and_new_boot_id
FAN_ALLOW_REBOOT=1 python3 -m pytest -q test_reboot.py::test_busy_and_replay
FAN_ALLOW_REBOOT=1 python3 -m pytest -q test_reboot.py::test_bootloader_ack_then_rom
```

Run these **one at a time**: RESET reboots the board back into CSV, while
BOOTLOADER leaves it in ROM and verifies the ROM actually appears (through the
same physical-identity continuity check the flashing script uses).

### Recovering from ROM

After `test_bootloader_ack_then_rom` (or any `make flash` that entered download
mode), the board is in ROM download mode and no longer speaks CSV.  Flash it
back with the explicit download procedure — no BOOT button needed:

```sh
cd ../..
make flash-download
```

The host unit tests (`test/proto_unit`, `make test`) cover the firmware parser
and dispatch/handlers without hardware; this Python layer is the host-side
complement.
