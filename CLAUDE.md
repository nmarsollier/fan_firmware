# fan_firmware Development Rules

Keep this file in a simple format so it can be read and edited quickly.

## Reference projects

- **`~/Dev/eaf_firmware`** — focuser on the same ESP32-S3 Super Mini board. Source
  for the WS2812 LED (RMT) driver and the single-USB flashing workflow.
- **`~/Dev/amb_firmware`** — ambient/vibration sensor on the same board.
- **`~/Dev/bft_firmware`** — ESP32-S3 fork equatorial mount firmware (the mount
  this fan pairs with). Reference for the USB CDC-ACM serial protocol.
- **`~/Dev/mount_panel`** — Go gateway (Alpaca/UI). Exposes the Alpaca Switch for
  this project. The gateway side of PROTO01 is out of scope here.

## Project definition

- Primary-mirror fan controller for a Newtonian telescope, on ESP32-S3.
- **Autonomous** controller: the fan, button, AUTO timing and LED work without
  USB, PC or the sensor (D13). USB and the DS18B20 are optional features.
- Functions: fan control (Noctua NF-A8 PWM 12 V with relay), mirror temperature
  (DS18B20, 1-wire, optional) and an onboard RGB status LED (WS2812).
- 12 V supply (fan and ESP); the ESP is also powered over USB.
- USB CDC-ACM communication with the **PROTO01 CSV line protocol** — the
  authoritative wire contract is [`docs/PROTO01_SPECIFICATION.md`](docs/PROTO01_SPECIFICATION.md).
- Hardware detail in `README.md` and `BOARD.md`.

## Flashing policy (D19)

**Only one ESP32 is connected during firmware flashing; selecting the correct
firmware and hardware profile is entirely the operator's responsibility.**  The
flashing tooling must not verify device identity, installed-firmware
compatibility or profile/hardware match — it only performs the operations needed
to flash the connected board (port availability, protocol communication, entering
and detecting the ROM, and the build/flash results).  This is a general
architecture rule for the whole ecosystem (MOUNT, FAN, EAF, AMB); here it only
affects `scripts/flash.py`.  The PROTO01 validation rules are unchanged for
normal use.

## Documentation

The root `README.md` is concise and operational, with the sections Overview,
Features, Requirements, Build, Flash, Tests and Documentation, and links to the
detailed documents instead of duplicating them.  This file (`CLAUDE.md`) is the
authoritative source of project rules and development guidelines.  Keep
architecture and hardware in `BOARD.md`, the wire contract in
`docs/PROTO01_SPECIFICATION.md`, the acceptance procedure in `docs/ACCEPTANCE.md`
and the test coverage in `test/proto/README.md`.

## Architecture

Layers, outside-in:

```
Desktop app (Go) (Alpaca/UI) → USB CDC-ACM → Proto → Fan → GPIO (hardware)
```

- **config** (`main/config/`) — functional constants shared by all variants.
- **profiles** (`main/profiles/`) — build-time hardware profile: GPIO assignment
  and sensor availability (D16/D17/D18).
- **led** (`main/led/`) — the onboard RGB status LED (WS2812 via RMT).
- **ds18b20** (`main/ds18b20/`) — DS18B20 mirror temperature (1-wire, non-blocking read).
- **fan** (`main/fan/`) — Noctua PWM + relay + modes (off/auto/manual).
- **usb_cdc** (`main/usb_cdc/`) — USB CDC-ACM transport (TinyUSB).
- **proto** (`main/proto/`) — PROTO01 CSV protocol (framing, dispatch, session, idempotency, handlers).
- **buttons** (`main/buttons/`) — local button (fan mode cycle).
- **runtime** (`main/runtime/`) — init and main loop.

## Current state

Implemented and frozen (development audit closed):

- `led` — onboard RGB status LED: red off, green auto, blue manual, green beacon =
  persistent sensor failure (sequential two-pulse animation).
- `ds18b20` — mirror temperature (optional): non-blocking read, periodic
  re-detection, persistent-failure recovery.
- `fan` — Noctua PWM + relay, modes off/auto/manual; AUTO runs user speed 100 for
  45 minutes after power-on then user speed 1; manual speed default 60; GPIO/LEDC
  apply failures are reported (STATE → ERROR_STATE) and retried (A26).
- `usb_cdc` — TinyUSB CDC-ACM transport, incl. download-mode handoff for
  single-USB flashing and quiesce-before-uninstall.
- `proto` — PROTO01 CSV (`proto=2`, `device_id="fan"`, 8 commands: HANDSHAKE,
  CAPABILITIES, STATE, CONFIG_GET, MODE, SPEED, BOOTLOADER, RESET).
- `buttons` — one push-to-GND button (GPIO 3): fan mode cycle AUTO → MANUAL → OFF → AUTO.
- `runtime` — init (fan/button essential; NVS/LED/sensor/USB non-fatal) + 200 ms periodic loop.

The build selects exactly one hardware profile via `FAN_PROFILE` (`bft` = no
sensor, `stella` = DS18B20 on GPIO 7); business code reads `fan_profile` and
never branches on the profile name (D16/D17/D18).

The owner-approved decisions are D1–D19 (spec §16). The host tooling lives in
`scripts/` (flashing) and `test/proto/` (Python tests); firmware host tests are in
`test/proto_unit/`.

## General rules

- Never commit or push to GitHub without explicit authorization.
- Commit only when the whole feature is verified and compiling.
- Always base on code on disk as the single source of truth. Source code is the
  only valid reference for implementation details.
- Before any change, read the current state of the file to modify.
- Project written in C, following a functional style when possible.
- Modules separated by domain, each domain in a folder under `main/`.
- Each domain exposes:
    - `domain.h` — public API (functions other modules may call)
    - `domain_internal.h` — internal API (functions shared only among the module's files)
- One `.c` file per use case within each module.
- Public functions start with the module name followed by `_`.
- A module's state variables are never accessed directly from outside, only
  through the module's public functions.
- Respect: DRY - YAGNI - KISS.
- Header documentation describes the business problem or use case the function
  solves, not implementation details.
- Only comment code when it is hard for a human to understand.
- Code, comments and documentation (`.c`, `.h` and `.md`) are written in English.

## Code conventions

- **Language**: C (not C++)
- **snake_case** for functions and variables
- **UPPER_CASE** for macros and defines
- **Headers**: `#pragma once`, includes organized: the module's own first, then framework libraries
- **Logging**: `ESP_LOGI()`, `ESP_LOGW()`, `ESP_LOGE()` with a static tag per file
- **Results**: module functions return `bool` success or `esp_err_t`; the protocol
  uses the numeric result codes of `docs/PROTO01_SPECIFICATION.md` §9.
