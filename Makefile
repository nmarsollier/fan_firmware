# fan_firmware — top-level convenience Makefile.
#
#   make flash          flash a CSV (PROTO01) board: handshake → identity check →
#                       BOOTLOADER → ROM, then flash — no BOOT button needed.
#   make flash-legacy   one-time first update of a board still on the old JSON
#                       protocol (explicit, never an automatic fallback).
#   make flash-download flash a board already in ROM download mode (first flash).
#   make enter-flash    only put the module into ROM download mode.
#
# `flash` sends the CSV `7 BOOTLOADER` command over the USB CDC port, waits for
# the USB-Serial-JTAG (download) port to enumerate, then runs idf.py against it.
# `flash-legacy` sends the old JSON `action/device/bootloader` after validating
# identity, for boards not yet migrated. `flash-download` targets a blank board
# (no app to answer the command). The firmware itself is built with idf.py
# (CMake), not make.

MAKEFLAGS += --no-print-directory

.PHONY: flash flash-legacy flash-download enter-flash

# Button-less flash: enter download mode, then flash the re-enumerated port.
# The ESP-IDF environment is sourced so idf.py resolves inside scripts/flash.py.
flash:
	@bash -c 'source "$$HOME/.espressif/v6.0.1/esp-idf/export.sh" && python3 scripts/flash.py $(PORT)'

# One-time first update from the pre-CSV JSON firmware (explicit legacy path).
flash-legacy:
	@bash -c 'source "$$HOME/.espressif/v6.0.1/esp-idf/export.sh" && python3 scripts/flash.py --legacy $(PORT)'

# First flash of a blank board: it is already in ROM download mode (no app is
# running to answer the bootloader command), so flash the download port directly.
flash-download:
	@bash -c 'source "$$HOME/.espressif/v6.0.1/esp-idf/export.sh" && python3 scripts/flash.py --download $(PORT)'

# PORT is optional: pass it (PORT=/dev/cu.usbmodem...), or the script
# requires a single /dev/cu.usbmodem* device.
enter-flash:
	@bash -c 'source "$$HOME/.espressif/v6.0.1/esp-idf/export.sh" && python3 scripts/enter_download.py $(PORT)'
