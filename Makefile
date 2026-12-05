# fan_firmware — top-level convenience Makefile.
#
#   make build PROFILE=bft             build the firmware for a profile
#   make flash PROFILE=bft             handshake → BOOTLOADER → ROM → flash
#   make flash-legacy PROFILE=bft      one-time first update from JSON firmware
#   make flash-download PROFILE=bft    flash a board already in ROM download mode
#   make enter-flash                   only put the module into ROM download mode
#
# `PROFILE` is mandatory for build/flash and is `bft` or `stella` (P02):
#   bft     — hardware without a temperature sensor
#   stella  — hardware with the DS18B20 temperature sensor
# `enter-flash` does not build or install firmware, so it needs no profile.
#
# `flash` sends the CSV `7 BOOTLOADER` command over the USB CDC port, waits for
# the USB-Serial-JTAG (download) port to enumerate, then runs idf.py against it.
# `flash-legacy` sends the old JSON `action/device/bootloader` for boards not yet
# migrated. `flash-download` targets a blank board (no app to answer the command).
# The firmware itself is built with idf.py (CMake), not make.  Per D19, none of
# these verify device identity or firmware compatibility.

MAKEFLAGS += --no-print-directory

PROFILE ?=

.PHONY: build flash flash-legacy flash-download enter-flash require-profile

# Reject an empty or unknown profile before building/flashing.
require-profile:
	@case "$(PROFILE)" in \
	  bft|stella) ;; \
	  *) echo "error: PROFILE must be 'bft' or 'stella' (got '$(PROFILE)')"; exit 1;; \
	esac

build: require-profile
	@bash -c 'source "$$HOME/.espressif/v6.0.1/esp-idf/export.sh" && \
	          idf.py -D FAN_PROFILE=$(PROFILE) build'

flash: require-profile
	@bash -c 'source "$$HOME/.espressif/v6.0.1/esp-idf/export.sh" && \
	          python3 scripts/flash.py --profile $(PROFILE) $(PORT)'

flash-legacy: require-profile
	@bash -c 'source "$$HOME/.espressif/v6.0.1/esp-idf/export.sh" && \
	          python3 scripts/flash.py --profile $(PROFILE) --legacy $(PORT)'

flash-download: require-profile
	@bash -c 'source "$$HOME/.espressif/v6.0.1/esp-idf/export.sh" && \
	          python3 scripts/flash.py --profile $(PROFILE) --download $(PORT)'

enter-flash:
	@bash -c 'source "$$HOME/.espressif/v6.0.1/esp-idf/export.sh" && \
	          python3 scripts/enter_download.py $(PORT)'
