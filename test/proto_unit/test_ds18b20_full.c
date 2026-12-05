/*
 * DS18B20 state-machine unit tests — profile-aware.
 *
 * Standard profile (no sensor): ds18b20_init()/update() never touch OneWire and
 * report a permanently absent sensor (D18).
 * Temperature profile: init/absence, non-blocking conversion, redetection (D10),
 * loss and recovery (D11), over the real ds18b20_init.c + ds18b20_read.c +
 * ds18b20_parse.c with the 1-wire bus, FreeRTOS and esp_timer stubbed.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>

#include "ds18b20.h"
#include "fan_profile.h"
#include "onewire_crc.h"

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        g_failures++; \
        printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

extern bool g_onewire_new_fail;
extern int g_onewire_reset_result;
extern int g_onewire_write_result;
extern int g_onewire_read_result;
extern int g_onewire_new_calls, g_onewire_reset_calls;
extern int g_onewire_write_calls, g_onewire_read_calls;
extern uint8_t g_scratchpad[9];
extern void stub_ds18b20_set_time(int64_t us);

/* A valid 21.0625 °C scratchpad (raw 0x0151, 12-bit), with its Dallas CRC8. */
static void set_scratchpad_valid(void) {
    uint8_t sp[9] = { 0x51, 0x01, 0x00, 0x00, 0x7F, 0x00, 0x00, 0x00, 0x00 };
    sp[8] = onewire_crc8(0, sp, 8);
    memcpy(g_scratchpad, sp, sizeof(sp));
}

int main(void) {
    if (!fan_profile.hardware.has_temperature_sensor) {
        /* D18: the board has no sensor — OneWire is never brought up or touched,
         * and the sensor reads as permanently absent. */
        CHECK(ds18b20_init() == 0);
        CHECK(!ds18b20_is_present());
        CHECK(!ds18b20_reading_valid());
        CHECK(ds18b20_get_temperature_c() == 0.0f);
        CHECK(!ds18b20_persistent_failure());

        CHECK(g_onewire_new_calls == 0);
        CHECK(g_onewire_reset_calls == 0);
        CHECK(g_onewire_write_calls == 0);
        CHECK(g_onewire_read_calls == 0);

        for (int i = 0; i < 8; i++) {
            ds18b20_update();
        }
        CHECK(!ds18b20_is_present());
        CHECK(g_onewire_new_calls == 0);
        CHECK(g_onewire_reset_calls == 0);
        CHECK(g_onewire_write_calls == 0);
        CHECK(g_onewire_read_calls == 0);

        printf("%d checks, %d failures\n", g_checks, g_failures);
        return g_failures == 0 ? 0 : 1;
    }

    /* Temperature profile: absence at boot is not fatal. */
    g_onewire_new_fail = false;
    g_onewire_reset_result = -1;               /* no device on the bus */
    CHECK(ds18b20_init() != 0);
    CHECK(!ds18b20_is_present());
    CHECK(!ds18b20_reading_valid());

    /* D10: a later-connected sensor is detected on the next probe. */
    g_onewire_reset_result = 0;
    ds18b20_update();
    CHECK(ds18b20_is_present());

    /* A full conversion cycle yields a valid reading. */
    set_scratchpad_valid();
    g_onewire_write_result = 0;
    g_onewire_read_result = 0;
    stub_ds18b20_set_time(0);
    ds18b20_update();                          /* starts the conversion */
    CHECK(ds18b20_is_present());
    CHECK(!ds18b20_reading_valid());

    stub_ds18b20_set_time(750 * 1000);         /* conversion finished */
    ds18b20_update();                          /* reads and validates */
    CHECK(ds18b20_reading_valid());
    CHECK(ds18b20_get_temperature_c() == 21.0625f);
    CHECK(!ds18b20_persistent_failure());

    /* D11: consecutive failed reads mark a persistent failure and re-acquire. */
    g_onewire_reset_result = -1;               /* sensor goes away mid-run */
    for (int i = 0; i < 4; i++) {
        ds18b20_update();
    }
    CHECK(ds18b20_persistent_failure());
    CHECK(!ds18b20_is_present());              /* re-acquired → absent */

    /* D10: the sensor returns and a full cycle recovers. */
    g_onewire_reset_result = 0;
    set_scratchpad_valid();
    ds18b20_update();                          /* redetect */
    CHECK(ds18b20_is_present());

    stub_ds18b20_set_time(750 * 1000 + 100);   /* a later conversion */
    ds18b20_update();                          /* starts conversion */
    stub_ds18b20_set_time(750 * 1000 + 100 + 750 * 1000);
    ds18b20_update();                          /* reads */
    CHECK(ds18b20_reading_valid());
    CHECK(!ds18b20_persistent_failure());      /* recovery clears the failure */

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
