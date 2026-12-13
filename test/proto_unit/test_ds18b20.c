/*
 * DS18B20 scratchpad temperature parsing unit tests (A05/A06/A08/F11): resolution
 * extraction with the reserved bit masked, positive/negative/zero temperatures,
 * the physical range validation, and the power-on 85.0 °C default (a valid
 * temperature).  Pure, no hardware.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "ds18b20_parse.h"

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        g_failures++; \
        printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

/* Build a 12-bit scratchpad for the given raw temperature (sp[0..1]). */
static void set_raw(uint8_t sp[9], int16_t raw) {
    memset(sp, 0, 9);
    sp[0] = (uint8_t)(raw & 0xFF);
    sp[1] = (uint8_t)((raw >> 8) & 0xFF);
    sp[4] = 0x7F;   /* 12-bit resolution */
}

int main(void) {
    uint8_t sp[9];
    float t = 0.0f;

    /* 12-bit positive: 21.0625 °C (raw 337 = 0x0151). */
    memset(sp, 0, sizeof(sp));
    sp[0] = 0x51; sp[1] = 0x01; sp[4] = 0x7F;
    CHECK(ds18b20_parse_temperature(sp, &t) == ESP_OK);
    CHECK(t == 21.0625f);

    /* 12-bit negative: -10.125 °C (raw -162 = 0xFF5E, sign-extended). */
    memset(sp, 0, sizeof(sp));
    sp[0] = 0x5E; sp[1] = 0xFF; sp[4] = 0x7F;
    CHECK(ds18b20_parse_temperature(sp, &t) == ESP_OK);
    CHECK(t == -10.125f);

    /* Zero. */
    memset(sp, 0, sizeof(sp));
    sp[0] = 0x00; sp[1] = 0x00; sp[4] = 0x7F;
    CHECK(ds18b20_parse_temperature(sp, &t) == ESP_OK);
    CHECK(t == 0.0f);

    /* F11: the power-on default 85.0 °C is a valid physical temperature, not an
     * error — the convert-before-read ordering (not this parser) prevents it
     * being published as a fresh reading. */
    memset(sp, 0, sizeof(sp));
    sp[0] = 0x50; sp[1] = 0x05; sp[4] = 0x7F;
    CHECK(ds18b20_parse_temperature(sp, &t) == ESP_OK);
    CHECK(t == 85.0f);

    /* Reserved config bit 7 set → masked to 12-bit, never an OOB index (A05). */
    memset(sp, 0, sizeof(sp));
    sp[0] = 0x51; sp[1] = 0x01; sp[4] = 0xFF;
    CHECK(ds18b20_parse_temperature(sp, &t) == ESP_OK);
    CHECK(t == 21.0625f);

    /* 9-bit resolution masks the low 3 bits: 0x53 → 0x50 → 21.0 °C. */
    memset(sp, 0, sizeof(sp));
    sp[0] = 0x53; sp[1] = 0x01; sp[4] = 0x1F;
    CHECK(ds18b20_parse_temperature(sp, &t) == ESP_OK);
    CHECK(t == 21.0f);

    /* F11: the physical range is inclusive of both ends. */
    set_raw(sp, -880);                         /* -55.0 °C */
    CHECK(ds18b20_parse_temperature(sp, &t) == ESP_OK);
    CHECK(t == -55.0f);
    set_raw(sp, 2000);                         /* +125.0 °C */
    CHECK(ds18b20_parse_temperature(sp, &t) == ESP_OK);
    CHECK(t == 125.0f);

    /* F11: just outside the range is rejected. */
    set_raw(sp, -881);                         /* -55.0625 °C */
    CHECK(ds18b20_parse_temperature(sp, &t) == ESP_ERR_INVALID_STATE);
    set_raw(sp, 2001);                         /* +125.0625 °C */
    CHECK(ds18b20_parse_temperature(sp, &t) == ESP_ERR_INVALID_STATE);

    /* F11: raw register extremes are rejected (far outside the physical range). */
    set_raw(sp, 32767);                        /* +2047.9 °C */
    CHECK(ds18b20_parse_temperature(sp, &t) == ESP_ERR_INVALID_STATE);
    set_raw(sp, -32768);                       /* -2048.0 °C */
    CHECK(ds18b20_parse_temperature(sp, &t) == ESP_ERR_INVALID_STATE);

    /* F11: negative temperatures in every supported resolution (-10.0 °C). */
    for (uint8_t res = 0; res < 4; res++) {
        memset(sp, 0, sizeof(sp));
        sp[0] = 0x60; sp[1] = 0xFF;            /* raw -160 = -10.0 °C */
        sp[4] = (uint8_t)(0x1F | (res << 5));  /* 9/10/11/12-bit config bits */
        CHECK(ds18b20_parse_temperature(sp, &t) == ESP_OK);
        CHECK(t == -10.0f);
    }

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
