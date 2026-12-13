# FAN firmware — acceptance and audit traceability

Reference for the owner's final acceptance. It consolidates the product
description, the physical acceptance procedure, the D1–D19 decisions and the
F/A audit resolution matrix. The wire contract stays in
[`PROTO01_SPECIFICATION.md`](PROTO01_SPECIFICATION.md); the hardware facts stay
in [`../BOARD.md`](../BOARD.md); the entry point is [`../README.md`](../README.md).

## 1. Product description

FAN is an **autonomous** primary-mirror fan controller for a Newtonian
telescope, on an ESP32-S3. USB and the DS18B20 are **optional** features: the
fan, the button, the AUTO timing and the LED work with no PC, no USB and no
sensor (D13). The GPIO assignment is fixed at build; DS18B20 acquisition is always
supported, but the physical sensor is optional at runtime (D15).

- Boot in **AUTO**.
- AUTO runs **100 % PWM** (user speed 100) for the first 45 minutes after
  power-on, then **20 % PWM** (user speed 1) (D9).
- Manual speed default is **60** (D14); a host-set manual speed is preserved
  across mode changes and USB cycles and restored to 60 on reboot.
- **User speed** (1..100) is the single public unit; it is mapped once to PWM
  duty (20 %..100 %) internally. **RPM is a theoretical estimate** derived from
  the duty (450..2200), not a measurement — no tachometer is wired.
- Physical button: **AUTO → MANUAL → OFF → AUTO**.
- Switching mode after the first 45 minutes simply picks the AUTO speed the
  elapsed boot time dictates (100 before, 1 after).
- FAN operation is independent of the USB handshake and the sensor.

## 2. Build and test commands (verified)

```sh
# Firmware (ESP-IDF v6.0.1, idf.py from the export.sh below)
source "$HOME/.espressif/v6.0.1/esp-idf/export.sh"
idf.py build                          # (clean: idf.py fullclean && …)

# Host C tests (no ESP-IDF, no hardware)
cd test/proto_unit && make clean && make test

# Python no-hardware tests (pyserial + pytest required)
cd test/proto && python3 -m pytest -q test_csv_proto.py test_flash.py test_client.py

# Physical CDC tests (one fan board)
cd test/proto && python3 -m pytest -q test_fan.py
```

Tool versions used for the reported results: ESP-IDF v6.0.1 (idf.py),
`cc` (host C), Python 3 with pyserial 3.5 and pytest 9.1.1.

## 3. Physical acceptance procedure

Ordered steps. Marked **instrument** (needs a multimeter/scope/logic analyzer),
**owner** (needs the owner's judgement) or **destructive** (needs authorization
and a re-flash afterwards).

1. **Autonomous, no USB, no sensor** — power from 12 V only. Verify boot in
   AUTO, relay closed, PWM at 100 % duty (instrument). After 45 minutes, PWM
   drops to ~20 % duty (instrument). The fan runs and the LED is solid green.
2. **Button cycle** — with no USB, press the button: AUTO → MANUAL → OFF → AUTO.
   Verify the relay opens in OFF (fan stops) and the LED is green/blue/red/green
   across the cycle.
3. **Manual speed default** — enter MANUAL via the button: PWM duty corresponds
   to user speed 60 (~67 % duty). Power-cycle: mode returns to AUTO, and manual
   speed returns to 60 (instrument).
4. **Optional sensor** — with a DS18B20, `mirror_c` reports a plausible mirror
   temperature (STATE over USB). Remove the sensor: after the persistent window,
   the green beacon appears; reconnect it: normal indication returns (owner).
5. **USB PROTO01** — connect USB and run `python3 -m pytest -q test_fan.py`
   (normal CDC tests) and the no-hardware Python suites.
6. **RX FIFO isolation** — the `test_rx_isolation_between_sessions` case in
   `test_fan.py` verifies no residual byte leaks across a reconnect.
7. **RESET** — with authorization (`FAN_ALLOW_REBOOT=1`), run
   `test_reboot.py::test_reset_reboot_and_new_boot_id`: ACK, then a changed
   `boot_id` after reconnect (destructive).
8. **BOOTLOADER / ROM** — with authorization, run
   `test_reboot.py::test_bootloader_ack_then_rom`: ACK then ROM detection
   (destructive). Recover with `make flash-download`.
9. **Safe flashing** — `make flash` (normal CSV), `make flash-download` (explicit
   ROM). See `README.md`. Flashing does not verify device identity or
   firmware/hardware match (D19): the operator selects the correct firmware.

Only steps 7–9 are destructive and require authorization.

## 4. D1–D19 compliance matrix

| D | Contract | Implemented in |
|---|---|---|
| D1 | `device_type` 0=mount 1=accessories; FAN identity `device_id="fan"` | `proto_internal.h`, `proto_dispatch.c` |
| D2 | command ids scoped per device | `proto_internal.h`, `proto_dispatch.c` |
| D3 | removed `state/buttons`, `session_open`, `heartbeat`, `config/set`, `saved_rev`, `pwm_freq_hz`, constant `health`/`faults` | `proto_state.c`, `proto_config.c`, `proto_control.c` |
| D4 | keep `reset_reason` (exhaustive §7.3) | `proto_state.c:proto_reset_reason_wire` |
| D5 | superseded by D9 | `fan.c` (see D9) |
| D6 | Alpaca RPM range `0..rpm_max` (2200) | `proto_capabilities.c` |
| D7 | `17 RESET`, id 6 unassigned | `proto_internal.h`, `proto_action.c` |
| D8 | shared Go CSV transport, MOUNT first | out of scope (mount_panel) |
| D9 | AUTO in user-speed units (100 then 1) | `fan.c:fan_auto_speed` |
| D10 | sensor recovery / re-detection | `ds18b20_read.c` |
| D11 | LED persistent-failure beacon | `led_update.c`, `led_beacon.c` |
| D12 | failed BOOTLOADER → normal reboot | `proto_action.c`, `usb_cdc_init.c` |
| D13 | standalone operation, no leases | `main.c`, `runtime_setup.c` |
| D14 | default manual speed 60 | `config.h`, `fan.c` |
| D15 | optional sensor | `ds18b20_init.c`, `runtime_setup.c` |
| D16 | superseded — single fixed hardware config | `config.h` |
| D17 | superseded — GPIO assignment fixed in `config.h` | `config.h` |
| D18 | superseded — sensor acquisition always supported, optional at runtime | `config.h`, `ds18b20_init.c`, `proto_capabilities.c` |
| D19 | flashing policy — one ESP32, operator selects firmware, no identity check | `scripts/flash.py`, `CLAUDE.md` |

## 5. Hardware configuration (fixed)

The GPIO assignment is fixed at build — there is no hardware profile selection
(this supersedes D16/D17/D18).  DS18B20 acquisition is always supported, but the
physical sensor is optional at runtime.

| Function | Constant |
|---|---|
| Fan PWM | `FAN_PWM_GPIO` |
| Fan 12 V relay | `FAN_RELAY_GPIO` |
| Fan-mode button | `FAN_BUTTON_GPIO` |
| Status LED | `FAN_LED_GPIO` |
| DS18B20 1-wire | `FAN_DS18B20_GPIO` |

DS18B20 acquisition is always supported and the sensor is **optional at runtime**
(D15): an absent sensor at boot is not a fault and is re-probed (D10). The
CAPABILITIES `mirror_sensor` flag is always set (flags `15`).

## 6. F/A audit resolution matrix

Status legend: **R** = resolved (code + host test), **P** = pending physical
validation only (resolved in code/tests, needs the board), **S** = superseded by
a later owner decision (D19).

| Finding | Status | Resolution (file:function) | Regression test | Physical validation |
|---|---|---|---|---|
| F42 strict host validation | R | `scripts/csv_proto.py`, `scripts/flash.py` | `test/proto/test_csv_proto.py`, `test_flash.py` | — |
| F44 physical USB identity | S — superseded by D19 | — | — | — |
| F45 CDC suite lifecycle | R | `test/proto/test_fan.py`, `test_reboot.py` | same | P (RESET/BOOTLOADER) |
| F46 cmd/id correlation | R | `test/proto/client.py:request` | `test_client.py` | — |
| F47 quiesce-before-uninstall | R | `main/usb_cdc/usb_cdc_init.c:usb_cdc_quiesce` | `test_usb_cdc_conn` | P (real reboot) |
| A26 FAN hardware state | R | `main/fan/fan.c`, `proto_state.c` | `test_fan.c`, `test_dispatch.c` | P (real GPIO/LEDC) |
| A26.1 failure preservation | R | `main/fan/fan.c:fan_set_speed` | `test_fan.c` | P |
| A26.2 atomic snapshot | R | `main/fan/fan.c:fan_get_state`, `proto_state.c` | `test_dispatch.c` | — |
| A27 autonomous startup | R | `main/main.c`, `runtime_loop.c` | `test_runtime.c` | P (real boot) |
| A31 beacon phase progression | R | `main/led/led_beacon.c` | `test_led.c` | P (visual) |
| A32 LED initial recovery | R | `main/led/led_init.c`, `led_state.c` | `test_led.c` | P (real RMT) |

The earlier audit findings (A03–A25, A33 and F11–F25) are documented inline in
the affected sources and in `PROTO01_SPECIFICATION.md`; they are covered by the
existing host C suites and the wire-contract test in `test_dispatch.c`.  The
physical-identity and firmware-compatibility checks formerly associated with
flashing (F44, and the related F39/F43 restrictions) are superseded by D19 and
are no longer part of the flashing contract.

## 7. Remaining limitations (physical validation required)

1. `pdMS_TO_TICKS(1)` resolves to **0** at `CONFIG_FREERTOS_HZ=100`
   (`sdkconfig`). `vTaskDelay(0)` still forces a reschedule, so the quiesce
   coordination works; the "one tick" comment in `usb_cdc_init.c` is imprecise.
2. TinyUSB RX FIFO isolation across disconnect/reconnect is correct by design
   (disconnect → session reset, reconnect → frame reset), but the residual-FIFO
   path needs confirmation on real hardware.
3. Real RESET and BOOTLOADER (destructive), real GPIO/LEDC/RMT failure recovery,
   and autonomous operation without USB/sensor all require the board.

## 8. Recent corrections — traceability and acceptance (F09/F10/F11/F12/F19)

These identifiers belong to the latest audit and are unrelated to any earlier
findings that reused them.

| Correction | Main implementation | Reference test |
|---|---|---|
| F09 — OneWire bus recovery | `ds18b20_init.c`, `ds18b20_read.c` | `test_ds18b20_full` |
| F10 — sensor capability/presence semantics | `proto_capabilities.c`, `ds18b20.h` | `test_dispatch` |
| F11 — temperature range validation | `ds18b20_parse.c` | `test_ds18b20` |
| F12 — temporal isolation | `runtime_loop.c`, `runtime_internal.h` | `test_runtime` |
| F19 — runtime recovery | `runtime_loop.c`, `main.c` | `test_runtime` |

Status per correction: implementation complete and firmware build verified; the
reference host suite is green.

**Host-test verified:** F09 initial bus-creation failure, bounded retry and
recovery; F11 range boundaries, out-of-range rejection and 85 °C acceptance; F10
constant CAPABILITIES and sensor presence/validity; F12 control/peripheral tick
separation; F19 task-creation retry and reboot on exhaustion.

**Physical validation (pending):** F12 effective periodicity and behaviour under
OneWire/RMT timeouts; F09 recovery on a real RMT allocation failure; F19 reboot
cycle on a permanent creation failure; both FreeRTOS task stack margins under
load.
