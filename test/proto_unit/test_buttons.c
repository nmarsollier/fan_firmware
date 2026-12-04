/*
 * Buttons module unit tests — debounce and the local fan mode cycle
 * (AUTO → MANUAL → OFF → AUTO) over the real buttons.c and fan.c with GPIO,
 * esp_timer, LEDC and FreeRTOS stubbed.  No hardware.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "buttons.h"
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

extern int g_button_level;
extern void stub_button_sample(void);

static void press_and_update(void) {
    g_button_level = 0;                    /* pressed: push-to-GND (LOW) */
    for (int i = 0; i < 5; i++) {
        stub_button_sample();              /* 5 × 5 ms = 25 ms debounce */
    }
    buttons_update();
}

static void release(void) {
    g_button_level = 1;                    /* released (HIGH) */
    for (int i = 0; i < 5; i++) {
        stub_button_sample();
    }
}

int main(void) {
    fan_init();                            /* boots in AUTO */
    buttons_init();

    /* One press edge advances the mode cycle once (A25): AUTO → MANUAL. */
    press_and_update();
    CHECK(fan_get_mode() == FAN_MODE_MANUAL);
    CHECK(buttons_fan_mode_pressed() == true);

    /* A release produces no edge; the mode is unchanged. */
    release();
    buttons_update();
    CHECK(fan_get_mode() == FAN_MODE_MANUAL);
    CHECK(buttons_fan_mode_pressed() == false);

    /* MANUAL → OFF. */
    press_and_update();
    CHECK(fan_get_mode() == FAN_MODE_OFF);

    /* OFF → AUTO (full cycle back). */
    release();
    press_and_update();
    CHECK(fan_get_mode() == FAN_MODE_AUTO);

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
