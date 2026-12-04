# fan_firmware — Primary-mirror fan controller

Controls the primary-mirror cooling fan of a Newtonian telescope. This board drives
the fan and reads the mirror temperature; the focuser and the ambient/vibration
sensors live in their own boards (`eaf_firmware` and `amb_firmware`).

## Functionality

- Primary-mirror fan (Noctua NF-A8 PWM + 12 V relay), modes `off`/`auto`/`manual`.
- An **optional** mirror-temperature sensor (DS18B20) for telemetry — the fan runs
  identically without one (D15).
- An onboard RGB status LED (green = healthy, yellow = manual, beacon = persistent
  sensor failure).
- A local fan-mode cycle button (`auto` → `manual` → `off` → `auto`).
- A single USB connector for both the app (CDC-ACM) and flashing (ROM download).
- **Autonomous operation**: the fan, button, AUTO timing and LED work with or
  without USB or the sensor (D13).

## Implementation status (November 2026)

| Module | Role | Pins |
|---|---|---|
| `led` | Onboard RGB status LED (WS2812 via RMT): green normal, yellow manual. | `LED_GPIO` (GPIO48) |
| `ds18b20` | DS18B20 mirror temperature over 1-wire (driver: init, probe, non-blocking read). | `DS18B20_GPIO` (GPIO7) |
| `fan` | Noctua NF-A8 PWM (25 kHz) + relay; modes `off`/`auto`/`manual`. | PWM `FAN_PWM_GPIO` (GPIO1), relay `FAN_RELAY_GPIO` (GPIO8) |
| `buttons` | One local push button (active-low, debounced): fan mode cycle. | `BUTTON_FAN_MODE_GPIO` (GPIO3) |
| `usb_cdc` | USB CDC-ACM transport (TinyUSB) + download-mode handoff for flashing. | — |
| `proto` | PROTO01 CSV (`proto=2`, `device_id="fan"`); 8 commands (handshake/capabilities/state/config_get/mode/speed/reset/bootloader). | — |

The protocol contract is documented in [`main/proto/README.md`](main/proto/README.md).

## Hardware

| Component | Part |
|---|---|
| Microcontroller | ESP32-S3 Super Mini <https://www.amazon.com/dp/B0GY3M83NL> |
| Fan | Noctua NF-A8 PWM 12 V <https://www.amazon.com/dp/B00VG9PJBO> |
| Mirror temp sensor | DS18B20 <https://www.amazon.com/dp/B0FKG3HT9Q> |
| Step-down | LM2596 <https://www.amazon.com/gp/aw/d/B0GZ524QTV> |
| Relay | 12 V relay module <https://www.amazon.com/gp/aw/d/B0F3D1X27Y> |

## Electrical architecture

- The controller is fed with 12 V for the fan (and the ESP via a step-down).
- The fan has a relay that cuts only the fan's 12 V supply.
- The ESP32-S3 is powered two ways: USB from a PC, or 5 V from the 12 V rail via a step-down.

### Status LED

A single onboard RGB WS2812 (GPIO48), driven via RMT:

- Green — healthy (fan in `off` or `auto` mode).
- Yellow — fan in `manual` mode.
- Green beacon (blink-blink-pause) — a **persistent** sensor failure: a previously
  operative DS18B20 stopped providing valid readings (D11).  An absent sensor is a
  valid configuration and never a fault by itself (D15).

## Noctua NF-A8 PWM fan

Three modes: `off`, `auto` and `manual`. The button cycles them (`auto` → `manual`
→ `off` → `auto`); the mode is also settable from the protocol.  The fan starts in
`auto` and runs standalone without USB (D13).

- The fan's 12 V supply is switched by a relay on a dedicated GPIO (off in `off` mode).
- Speed is set with PWM on a GPIO at 25 kHz. The fan's PWM input has an internal
  5 V pull-up, so the 3.3 V GPIO drives it through an open-drain N-MOSFET (2N7002).
- Speeds are expressed in **user units** (1..100) throughout; the single user-speed
  → PWM transformation maps them to `FAN_MIN_PWM_PCT`..`FAN_MAX_PWM_PCT` % PWM
  (≈450–2200 RPM); 0 % stops it (D9).
- The protocol reports a **theoretical RPM** (`state` → `rpm`) derived from the
  PWM duty and Noctua's published 450–2200 RPM curve (0 when off). It is an
  estimate until the tachometer is wired.
- `manual` mode uses the speed set by the client, default `FAN_DEFAULT_MANUAL_SPEED`
  (60) until one is set (D14). `auto` runs at user speed 100 (100 % PWM) for the
  first `FAN_AUTO_HIGH_DURATION_US` (45 minutes) after power-on, then user speed 1
  (20 % PWM). The 45-minute period is measured from boot and is never reset by a
  mode change or a USB connect/disconnect (D9).

## Mirror temperature sensor — DS18B20 (optional)

- Placed on the back face of the primary mirror to measure the glass temperature.
  It is an **optional** product feature: a board without a sensor works normally
  and the sensor never influences the AUTO fan policy (D15).
- Read over 1-wire on GPIO 7 (RMT-backed; internal pull-up enabled, a 4.7 kΩ
  pull-up to 3.3 V is recommended). The read is non-blocking: a 12-bit
  conversion (~750 ms) runs between runtime-loop ticks.
- A sensor absent at boot is re-probed at a bounded interval (1 s); a sensor that
  stops reading is re-acquired automatically (D10).  Detection state is kept in
  RAM only.
- It is exposed to the gateway via `state` (`mirror_c`, `mirror_valid`,
  `sensor_present`).  A persistent failure of a previously-operative sensor
  drives the LED green beacon (D11); a never-detected sensor is not a fault (D15).

## Communication

USB-CDC with the PROTO01 CSV line protocol (one message per LF-terminated line).
Provides the fan state and mirror temperature, and processes the fan commands
needed for Alpaca. The Go gateway (`mount_panel`) implements the Alpaca Switch V3
(and the mirror-temperature reading) on top of this link. See
[`docs/PROTO01_SPECIFICATION.md`](docs/PROTO01_SPECIFICATION.md).

## Building and flashing

The board has a single USB-C connector: the app enumerates as a CDC-ACM serial
port, and flashing uses the same port after the firmware reboots into ROM download
mode — no BOOT button needed.

```sh
make flash            # build + button-less flash (CSV handshake + BOOTLOADER)
make flash-legacy     # one-time first update from the pre-CSV JSON firmware
make flash-download   # flash a board already in ROM download mode (first flash)
make enter-flash      # only enter download mode
```

`flash` validates the fan identity over the CSV handshake, sends the `BOOTLOADER`
command, waits for the download port, then runs `idf.py flash`. `flash-legacy`
targets a board still running the old JSON protocol (explicit, one-time).
`flash-download` targets a blank board that has no app to answer the command.

Before sending `BOOTLOADER`, `flash` records the board's USB location and, once
the board re-enumerates into ROM download mode, only probes a port at that same
physical location — a reused port name is never mistaken for the same board.  If
the location cannot be determined or the USB topology is ambiguous, it aborts
rather than flash a possibly-wrong device, and the explicit `make flash-download`
is the recovery path.

## Alpaca

The Go interface (`mount_panel`) exposes the fan power/speed/RPM and the mirror
temperature through the Alpaca Switch V3 interface.
