#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * Status LED — the onboard RGB indicator (WS2812 on FAN_LED_GPIO).
 *
 * OFF    — red (solid), the fan is off.
 * AUTO   — green (solid), the fan is in auto mode.
 * MANUAL — blue (solid), the fan is in manual mode.
 * ERROR  — green beacon (blink-blink-pause), a persistent fault: a previously
 *          operative mirror-temperature sensor stopped providing valid readings.
 *          An absent sensor is a valid configuration, not a fault (D15).
 *
 * All state decisions are made inside led_update(), the single public entry
 * point for LED state changes. No other module should call led_set_state()
 * directly.
 */
typedef enum {
    LED_STATE_OFF,
    LED_STATE_AUTO,
    LED_STATE_MANUAL,
    LED_STATE_ERROR
} LedState;

/* Initialise the WS2812 (RMT) driver and start in AUTO (green). */
void led_init(void);

/* Periodic update, called every ~200 ms from the peripheral task. */
void led_update(void);
