# fan_firmware — top-level convenience Makefile.
#
#   make build                         build the firmware
#   make flash                         handshake → BOOTLOADER → ROM → flash
#   make flash-download                flash a board already in ROM download mode
#   make enter-flash                   only put the module into ROM download mode
#
# The GPIO assignment is fixed at build in config.h — there is no hardware
# profile to select.
#
# `flash` sends the CSV `7 BOOTLOADER` command over the USB CDC port, waits for
# the USB-Serial-JTAG (download) port to enumerate, then runs idf.py against it.
# `flash-download` targets a blank board (no app to answer the command).
# The firmware itself is built with idf.py (CMake), not make.  Per D19, none of
# these verify device identity or firmware compatibility.

MAKEFLAGS += --no-print-directory

.PHONY: build flash flash-download enter-flash

build:
	@bash -c 'source "$$HOME/.espressif/v6.0.1/esp-idf/export.sh" && \
	          idf.py build'

flash:
	@bash -c 'source "$$HOME/.espressif/v6.0.1/esp-idf/export.sh" && \
	          python3 scripts/flash.py $(PORT)'

flash-download:
	@bash -c 'source "$$HOME/.espressif/v6.0.1/esp-idf/export.sh" && \
	          python3 scripts/flash.py --download $(PORT)'

enter-flash:
	@bash -c 'source "$$HOME/.espressif/v6.0.1/esp-idf/export.sh" && \
	          python3 scripts/enter_download.py $(PORT)'
