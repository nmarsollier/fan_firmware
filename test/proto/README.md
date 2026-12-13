# Fan protocol tests (Python)

Two independent layers:

- **No-hardware unit tests** — `test_csv_proto.py`, `test_flash.py`,
  `test_client.py`. They run against in-memory serial/port doubles (no board, no
  serial port) and cover the strict PROTO01 validation (F42), the flashing
  script's CSV flow (D19) and the CDC client API (F45).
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
BOOTLOADER leaves it in ROM and verifies the ROM actually appears (on the single
connected port — D19, no physical-identity check).

### Recovering from ROM

After `test_bootloader_ack_then_rom` (or any `make flash` that entered download
mode), the board is in ROM download mode and no longer speaks CSV.  Flash it
back with the explicit download procedure — no BOOT button needed:

```sh
cd ../..
make flash-download
```

## Host C suites (no hardware)

`test/proto_unit` compiles the **real** production modules against stubbed
hardware (GPIO/LEDC/RMT/1-wire/FreeRTOS/TinyUSB). No ESP32 and no ESP-IDF — just
a C compiler and `make`:

```sh
make -C test/proto_unit clean
make -C test/proto_unit test
```

The ten suites:

| Suite | Purpose |
|---|---|
| `test_proto` | CSV framing, field parsing, percent-decoding, writer |
| `test_dispatch` | handshake, dispatch, idempotency, pending action, wire contract, CAPABILITIES flags |
| `test_fan` | fan modes, AUTO timing, manual speed, GPIO/LEDC failure recovery |
| `test_ds18b20` | scratchpad parsing: range validation, negatives, resolutions, extremes, 85 °C |
| `test_usb_cdc` | CDC TX send path |
| `test_usb_cdc_conn` | CDC init/RX/tx connection cycle + quiesce |
| `test_led` | LED states, beacon timing, RMT failure recovery |
| `test_buttons` | button debounce + mode cycle |
| `test_ds18b20_full` | sensor absence/redetection/loss/recovery, bus-creation failure and recovery |
| `test_runtime` | autonomous startup, control/peripheral task separation, creation retry and reboot |

The host suites exercise the real production modules against stubbed hardware;
they do not verify real scheduler behaviour, physical latencies or concurrent
execution, which require the board.

## Hardware configuration

The GPIO assignment is fixed at build; DS18B20 acquisition is always supported,
but the physical sensor is optional at runtime. The CAPABILITIES `mirror_sensor`
flag is always set (flags `15`), and `test_capabilities` asserts it:

```sh
cd test/proto
python3 -m pytest -q test_fan.py   # flags must be 15
```
