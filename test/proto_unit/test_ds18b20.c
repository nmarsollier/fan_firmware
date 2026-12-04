/*
 * DS18B20 scratchpad temperature parsing unit tests (A05/A06/A08): resolution
 * extraction with the reserved bit masked, positive/negative/zero temperatures,
 * the power-on 85.0 °C default, and the 9-bit low-bit masking.  Pure, no hardware.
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

    /* Power-on default 85.0 °C is rejected, not returned as a reading. */
    memset(sp, 0, sizeof(sp));
    sp[0] = 0x50; sp[1] = 0x05; sp[4] = 0x7F;
    CHECK(ds18b20_parse_temperature(sp, &t) == ESP_ERR_INVALID_STATE);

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

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
