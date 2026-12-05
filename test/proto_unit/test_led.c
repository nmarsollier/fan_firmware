/*
 * LED module unit tests — A31 (beacon timing, two distinguishable pulses) and
 * A32 (initial RMT failure not marked applied; recovery; NORMAL/MANUAL/ERROR
 * transitions under transient RMT failures), over the real led module with RMT,
 * fan, ds18b20, esp_timer and FreeRTOS stubbed.  No hardware.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "led.h"
#include "fan.h"

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        g_failures++; \
        printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

extern FanMode g_led_fan_mode;
extern bool g_led_persistent_failure;
extern bool g_rmt_transmit_fail;
extern int g_rmt_r, g_rmt_g, g_rmt_b;
extern void stub_led_set_time(int64_t us);

int main(void) {
    /* A32: the first RMT transmission fails during led_init(); AUTO is not
     * marked applied (no color is emitted) and led_update() recovers it. */
    g_rmt_transmit_fail = true;
    led_init();
    CHECK(g_rmt_g == -1);                      /* no color transmitted */

    g_rmt_transmit_fail = false;
    led_update();                              /* AUTO, healthy → retry AUTO */
    CHECK(g_rmt_g == 64 && g_rmt_r == 0);      /* solid green recovered */

    /* A31: the beacon produces two distinguishable on pulses per period. */
    g_led_fan_mode = FAN_MODE_AUTO;
    g_led_persistent_failure = true;
    stub_led_set_time(0);
    led_update();
    CHECK(g_rmt_g == 64);                      /* ON1 */

    stub_led_set_time(200 * 1000);
    led_update();
    CHECK(g_rmt_g == 0);                       /* OFF1 */

    stub_led_set_time(400 * 1000);
    led_update();
    CHECK(g_rmt_g == 64);                      /* ON2 */

    stub_led_set_time(600 * 1000);
    led_update();
    CHECK(g_rmt_g == 0);                       /* OFF2 (pause) */

    stub_led_set_time(1400 * 1000);
    led_update();
    CHECK(g_rmt_g == 64);                      /* wrapped → ON1 again */

    /* Back to a healthy AUTO. */
    g_led_persistent_failure = false;
    led_update();
    CHECK(g_rmt_g == 64 && g_rmt_r == 0);      /* solid green */

    /* A31: an irregular, lagging runtime tick never skips a beacon phase — the
     * two pulses stay distinguishable even with 500 ms (not 200 ms) ticks. */
    g_led_persistent_failure = true;
    stub_led_set_time(0);
    led_update();                              /* fresh beacon: ON1 green */
    CHECK(g_rmt_g == 64);

    stub_led_set_time(500 * 1000);             /* slow tick */
    led_update();                              /* advances one phase → OFF1 */
    CHECK(g_rmt_g == 0);

    stub_led_set_time(1000 * 1000);            /* slow tick */
    led_update();                              /* → ON2 green */
    CHECK(g_rmt_g == 64);

    stub_led_set_time(1500 * 1000);
    led_update();                              /* → OFF2 off */
    CHECK(g_rmt_g == 0);

    g_led_persistent_failure = false;
    led_update();
    CHECK(g_rmt_g == 64 && g_rmt_r == 0);      /* solid green again */

    /* A32: a transient RMT failure keeps the previous state (AUTO, green);
     * once the peripheral recovers the MANUAL state applies (blue). */
    g_led_fan_mode = FAN_MODE_MANUAL;
    g_rmt_transmit_fail = true;
    led_update();                              /* wants MANUAL, apply fails */
    CHECK(g_rmt_r == 0 && g_rmt_g == 64);      /* still green (AUTO) */

    g_rmt_transmit_fail = false;
    led_update();                              /* MANUAL applies now */
    CHECK(g_rmt_r == 0 && g_rmt_g == 0 && g_rmt_b == 64);   /* blue (manual) */

    /* OFF shows red. */
    g_led_fan_mode = FAN_MODE_OFF;
    led_update();
    CHECK(g_rmt_r == 64 && g_rmt_g == 0 && g_rmt_b == 0);   /* red (off) */

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
