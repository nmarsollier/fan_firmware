/*
 * FAN module unit tests — D9 (AUTO user-speed units), D14 (default manual speed
 * 60), the mode/relay/off behaviour and the coherent snapshot, over the real
 * fan.c with GPIO/LEDC/FreeRTOS/esp_timer stubbed.  No hardware.
 */
#include <stdio.h>
#include <stdint.h>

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

extern void stub_fan_set_time(int64_t us);
extern bool g_gpio_fail;
extern bool g_ledc_fail;
extern int g_gpio_set_level_calls;
extern int g_ledc_set_duty_calls;

int main(void) {
    fan_init();

    /* Boot in AUTO; D14: manual speed default 60. */
    CHECK(fan_get_mode() == FAN_MODE_AUTO);
    CHECK(fan_get_manual_speed() == 60);

    /* D9: AUTO high (t < 45 min) is user speed 100 → 100 % PWM, relay on. */
    CHECK(fan_get_effective_speed() == 100);
    CHECK(fan_get_intensity_pct() == 100);
    CHECK(fan_get_power() == true);
    CHECK(fan_get_rpm() == 2200);

    /* D9: AUTO low (t >= 45 min) is user speed 1 → 20 % PWM (not the old 35 %). */
    stub_fan_set_time(45LL * 60 * 1000000);
    fan_update();
    CHECK(fan_get_effective_speed() == 1);
    CHECK(fan_get_intensity_pct() == 20);
    CHECK(fan_get_rpm() == 450);

    /* D14: MANUAL starts at the default speed 60. */
    fan_set_mode(FAN_MODE_MANUAL);
    CHECK(fan_get_effective_speed() == 60);
    CHECK(fan_get_intensity_pct() == 67);

    /* Manual speed settable, remembered, and applied in MANUAL. */
    fan_set_speed(80);
    CHECK(fan_get_manual_speed() == 80);
    CHECK(fan_get_effective_speed() == 80);

    /* OFF: relay off, speed 0, PWM 0, RPM 0. */
    fan_set_mode(FAN_MODE_OFF);
    CHECK(fan_get_power() == false);
    CHECK(fan_get_effective_speed() == 0);
    CHECK(fan_get_intensity_pct() == 0);
    CHECK(fan_get_rpm() == 0);

    /* D14: the manual speed is preserved across mode changes. */
    fan_set_mode(FAN_MODE_MANUAL);
    CHECK(fan_get_effective_speed() == 80);

    /* Speed clamping (1..100). */
    fan_set_speed(0);
    CHECK(fan_get_manual_speed() == 1);
    fan_set_speed(101);
    CHECK(fan_get_manual_speed() == 100);
    fan_set_speed(60);
    CHECK(fan_get_manual_speed() == 60);

    /* Coherent snapshot. */
    FanState st;
    fan_get_state(&st);
    CHECK(st.mode == FAN_MODE_MANUAL);
    CHECK(st.power == true);
    CHECK(st.speed == 60);
    CHECK(st.manual_speed == 60);
    CHECK(st.intensity_pct == 67);
    CHECK(st.rpm >= 450 && st.rpm <= 2200);

    /* A25: the atomic mode cycle AUTO → MANUAL → OFF → AUTO. */
    fan_set_mode(FAN_MODE_AUTO);
    fan_cycle_mode();
    CHECK(fan_get_mode() == FAN_MODE_MANUAL);
    fan_cycle_mode();
    CHECK(fan_get_mode() == FAN_MODE_OFF);
    fan_cycle_mode();
    CHECK(fan_get_mode() == FAN_MODE_AUTO);

    /* A26: a GPIO/LEDC apply failure is reported (set_mode/set_speed return false)
     * and fan_apply_failed() stays true until the state re-applies. */
    fan_set_mode(FAN_MODE_MANUAL);
    CHECK(fan_apply_failed() == false);

    g_gpio_fail = true;
    CHECK(fan_set_mode(FAN_MODE_AUTO) == false);
    CHECK(fan_apply_failed() == true);             /* pending failure */
    g_gpio_fail = false;
    fan_update();                                  /* recover on the next tick */
    CHECK(fan_apply_failed() == false);

    CHECK(fan_set_mode(FAN_MODE_MANUAL) == true);  /* back to MANUAL */
    g_ledc_fail = true;
    CHECK(fan_set_speed(50) == false);             /* PWM apply fails in MANUAL */
    CHECK(fan_apply_failed() == true);
    g_ledc_fail = false;
    CHECK(fan_set_mode(FAN_MODE_AUTO) == true);    /* recovers */
    CHECK(fan_apply_failed() == false);

    /* A26: once applied, fan_update() does not rewrite unchanged hardware. */
    {
        int gpio_before = g_gpio_set_level_calls;
        int ledc_before = g_ledc_set_duty_calls;
        fan_update();                              /* AUTO, no change */
        CHECK(g_gpio_set_level_calls == gpio_before);
        CHECK(g_ledc_set_duty_calls == ledc_before);
    }

    /* A26.1: a relay failure is not masked by a successful PWM-only speed apply. */
    g_gpio_fail = true;
    CHECK(fan_set_mode(FAN_MODE_MANUAL) == false); /* relay apply fails */
    CHECK(fan_apply_failed() == true);

    /* SPEED applies PWM only; the pending relay failure must survive (and be
     * retried with a full apply), not be cleared by the PWM success. */
    CHECK(fan_set_speed(80) == false);             /* full re-apply still fails on GPIO */
    CHECK(fan_apply_failed() == true);

    /* Once GPIO recovers, the full state re-applies and the failure clears. */
    g_gpio_fail = false;
    fan_update();
    CHECK(fan_apply_failed() == false);
    CHECK(fan_get_effective_speed() == 80);        /* MANUAL speed applied */

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
