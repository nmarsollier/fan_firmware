# fan_firmware — Primary-mirror fan controller

Autonomous primary-mirror cooling-fan controller for a Newtonian telescope, on an
ESP32-S3 Super Mini. It drives a Noctua NF-A8 PWM fan through a 12 V relay, reads
the mirror temperature (optional DS18B20) and shows status on an RGB LED. USB and
the sensor are **optional**: the fan, the button, the AUTO timing and the LED work
with no PC, no USB and no sensor.

The GPIO assignment is fixed at build in `config.h`; see [`BOARD.md`](BOARD.md)
for the full board details.

## Prerequisites

| Operation | Requirements |
|---|---|
| Firmware build / flash | ESP-IDF **v6.0.1** |
| Host C tests | a C compiler (`cc`/`gcc`) + `make` (no ESP-IDF, no hardware) |
| Python tests | Python 3 + `pyserial` + `pytest` |

```sh
# ESP-IDF environment (firmware build/flash only)
source "$HOME/.espressif/v6.0.1/esp-idf/export.sh"

# Python dependencies (tests only)
python3 -m pip install pyserial pytest
```

## Build

```sh
make build
```

Direct idf.py commands:

```sh
idf.py build
```

- **Clean build** — `idf.py fullclean && idf.py build`.
- **Incremental build** — a second `build` only recompiles what changed.
- **Output** — `build/fan_firmware.bin`.

## Flash

```sh
make flash                      # normal CSV flashing
```

The script auto-detects a single `/dev/cu.usbmodem*` port, or pass one explicitly:

```sh
make flash PORT=/dev/cu.usbmodem123
```

Other procedures:

```sh
make enter-flash                # only enter ROM download mode
make flash-download             # flash a board already in ROM download mode
```

- `enter-flash` only puts the module into ROM download mode, without building or
  flashing.
- `flash-download` flashes a board already in ROM download mode — a blank board,
  or recovery after the installed firmware stops responding over the protocol.

**Port enumeration (macOS):** the ROM is detected by enumerating
`/dev/cu.usbmodem*`. Pass `PORT` to name a specific device; it must also be a
`/dev/cu.usbmodem*` port.

**D19 — flashing policy:** only one ESP32 is connected during flashing; selecting
the correct firmware is entirely the operator's responsibility. No device
identity or firmware-compatibility verification is performed.

## Testing without hardware

No ESP32 and no ESP-IDF are needed for the host C tests.

```sh
make -C test/proto_unit clean
make -C test/proto_unit test
```

The ten host C suites exercise the real production modules against stubbed
hardware; see [`test/proto/README.md`](test/proto/README.md) for the suite list.

The Python tests without hardware (install `pyserial` and `pytest` first):

```sh
cd test/proto
python3 -m pytest -q test_csv_proto.py test_flash.py test_client.py
```

## Testing with hardware

These require a real board connected over USB.

```sh
cd test/proto
python3 -m pytest -q test_fan.py   # CAPABILITIES flags must be 15
```

The suite auto-detects the port and validates identity via the handshake.
CAPABILITIES flags are `15` (rpm, mirror_sensor, reset, bootloader).

## Destructive tests

These reboot the board or leave it in ROM download mode and require
`FAN_ALLOW_REBOOT=1`. Run them one at a time:

```sh
cd test/proto
FAN_ALLOW_REBOOT=1 python3 -m pytest -q test_reboot.py::test_reset_reboot_and_new_boot_id
FAN_ALLOW_REBOOT=1 python3 -m pytest -q test_reboot.py::test_busy_and_replay
FAN_ALLOW_REBOOT=1 python3 -m pytest -q test_reboot.py::test_bootloader_ack_then_rom
```

- **RESET** reboots back into CSV with a new `boot_id`.
- **BUSY/replay** checks RESET idempotency while the deferred action is pending.
- **BOOTLOADER** enters ROM download mode and verifies the ROM appears — run it
  **last**, as it leaves the board in ROM.

Recover from ROM with:

```sh
make flash-download
```

## Testing summary

| Category | Command | Hardware | ESP-IDF | Python |
|---|---|---|---|---|
| Host C tests | `make -C test/proto_unit test` | no | no | no |
| Python without hardware | `python3 -m pytest -q test_csv_proto.py test_flash.py test_client.py` | no | no | yes |
| Physical CDC | `python3 -m pytest -q test_fan.py` | yes | no | yes |
| Destructive | `FAN_ALLOW_REBOOT=1 python3 -m pytest -q test_reboot.py::…` | yes | no | yes |

## Documentation

- Wire contract and decisions D1–D19: [`docs/PROTO01_SPECIFICATION.md`](docs/PROTO01_SPECIFICATION.md)
- Hardware: [`BOARD.md`](BOARD.md)
- Physical acceptance: [`docs/ACCEPTANCE.md`](docs/ACCEPTANCE.md)
- Test coverage: [`test/proto/README.md`](test/proto/README.md)
- Development rules: [`CLAUDE.md`](CLAUDE.md)
