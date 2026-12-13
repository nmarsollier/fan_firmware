# FAN PROTO01 protocol unit tests — pure CSV framing/parsing/serialization, plus
# dispatch/handshake/idempotency/pending-action over the real proto layer with
# stubbed fan/ds18b20 and ESP, and the real fan/buttons/led/ds18b20/runtime
# modules over stubbed hardware.
#
#   make test                        run all suites
#   make clean                       remove all test binaries

CC      ?= cc
ROOT    := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))../..
PROTO   := $(ROOT)/main/proto
STUBS   := stubs

CFLAGS  := -std=c11 -O2 -Wall -Wextra \
           -I$(STUBS) -I$(ROOT)/main -I$(PROTO) \
           -I$(ROOT)/main/config -I$(ROOT)/main/fan \
           -I$(ROOT)/main/ds18b20 -I$(ROOT)/main/led -I$(ROOT)/main/buttons \
           -I$(ROOT)/main/runtime -I$(ROOT)/main/usb_cdc

# Pure core (framing + parse + serialize).
PURE_SRCS := $(PROTO)/proto_line.c $(PROTO)/proto_csv.c

# Dispatch/handlers/session/frame, linked against the fan/ds18b20 + ESP stubs.
DISPATCH_SRCS := $(PURE_SRCS) \
                 $(PROTO)/proto_session.c $(PROTO)/proto_dispatch.c \
                 $(PROTO)/proto_frame.c \
                 $(PROTO)/proto_capabilities.c $(PROTO)/proto_state.c \
                 $(PROTO)/proto_config.c $(PROTO)/proto_control.c \
                 $(PROTO)/proto_action.c \
                 stubs.c

# The real fan module over GPIO/LEDC/FreeRTOS/esp_timer stubs.
FAN_SRCS := $(ROOT)/main/fan/fan.c fan_stubs.c

# Pure DS18B20 temperature parsing.
DS18B20_PARSE := $(ROOT)/main/ds18b20/ds18b20_parse.c

# The real USB CDC TX module over TinyUSB/FreeRTOS stubs.
USB_CDC_SRCS := $(ROOT)/main/usb_cdc/usb_cdc_tx.c usb_cdc_stubs.c

# The full USB CDC connection/RX cycle (init + rx + tx) over TinyUSB stubs.
USB_CDC_FULL_SRCS := $(ROOT)/main/usb_cdc/usb_cdc_init.c \
                     $(ROOT)/main/usb_cdc/usb_cdc_rx.c \
                     $(ROOT)/main/usb_cdc/usb_cdc_tx.c \
                     usb_cdc_full_stubs.c

# The real LED module over RMT/fan/ds18b20/esp_timer stubs.
LED_SRCS := $(ROOT)/main/led/led_init.c $(ROOT)/main/led/led_state.c \
            $(ROOT)/main/led/led_update.c $(ROOT)/main/led/led_beacon.c \
            led_stubs.c

# The real buttons + fan modules over GPIO/LEDC/esp_timer stubs.
BUTTONS_SRCS := $(ROOT)/main/buttons/buttons.c $(ROOT)/main/fan/fan.c fan_stubs.c

# The real DS18B20 init/read/parse over 1-wire/esp_timer/FreeRTOS stubs.
DS18B20_FULL_SRCS := $(ROOT)/main/ds18b20/ds18b20_init.c \
                     $(ROOT)/main/ds18b20/ds18b20_read.c \
                     $(ROOT)/main/ds18b20/ds18b20_parse.c \
                     ds18b20_stubs.c

# The real runtime setup/loop over module-init/task stubs.
RUNTIME_SRCS := $(ROOT)/main/runtime/runtime_setup.c \
                $(ROOT)/main/runtime/runtime_loop.c \
                runtime_stubs.c

.PHONY: test clean

test: test_proto test_dispatch test_fan test_ds18b20 test_usb_cdc test_usb_cdc_conn \
      test_led test_buttons test_ds18b20_full test_runtime
	./test_proto
	./test_dispatch
	./test_fan
	./test_ds18b20
	./test_usb_cdc
	./test_usb_cdc_conn
	./test_led
	./test_buttons
	./test_ds18b20_full
	./test_runtime

test_proto: test_proto.c $(PURE_SRCS) $(PROTO)/proto_line.h $(PROTO)/proto_csv.h
	$(CC) $(CFLAGS) test_proto.c $(PURE_SRCS) -lm -o $@

test_dispatch: test_dispatch.c $(DISPATCH_SRCS) $(PROTO)/proto_internal.h
	$(CC) $(CFLAGS) test_dispatch.c $(DISPATCH_SRCS) -lm -o $@

test_fan: test_fan.c $(FAN_SRCS) $(ROOT)/main/fan/fan.h
	$(CC) $(CFLAGS) test_fan.c $(FAN_SRCS) -lm -o $@

test_ds18b20: test_ds18b20.c $(DS18B20_PARSE) $(ROOT)/main/ds18b20/ds18b20_parse.h
	$(CC) $(CFLAGS) test_ds18b20.c $(DS18B20_PARSE) -lm -o $@

test_usb_cdc: test_usb_cdc.c $(USB_CDC_SRCS) $(ROOT)/main/usb_cdc/usb_cdc.h
	$(CC) $(CFLAGS) test_usb_cdc.c $(USB_CDC_SRCS) -lm -o $@

test_usb_cdc_conn: test_usb_cdc_conn.c $(USB_CDC_FULL_SRCS) $(ROOT)/main/usb_cdc/usb_cdc.h
	$(CC) $(CFLAGS) test_usb_cdc_conn.c $(USB_CDC_FULL_SRCS) -lm -o $@

test_led: test_led.c $(LED_SRCS) $(ROOT)/main/led/led.h $(ROOT)/main/led/led_internal.h
	$(CC) $(CFLAGS) test_led.c $(LED_SRCS) -lm -o $@

test_buttons: test_buttons.c $(BUTTONS_SRCS) $(ROOT)/main/buttons/buttons.h $(ROOT)/main/fan/fan.h
	$(CC) $(CFLAGS) test_buttons.c $(BUTTONS_SRCS) -lm -o $@

test_ds18b20_full: test_ds18b20_full.c $(DS18B20_FULL_SRCS) $(ROOT)/main/ds18b20/ds18b20.h
	$(CC) $(CFLAGS) test_ds18b20_full.c $(DS18B20_FULL_SRCS) -lm -o $@

test_runtime: test_runtime.c $(RUNTIME_SRCS) $(ROOT)/main/runtime/runtime.h
	$(CC) $(CFLAGS) test_runtime.c $(RUNTIME_SRCS) -lm -o $@

clean:
	rm -f test_proto test_dispatch test_fan test_ds18b20 test_usb_cdc test_usb_cdc_conn \
	      test_led test_buttons test_ds18b20_full test_runtime
