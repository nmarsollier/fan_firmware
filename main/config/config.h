#pragma once

/*
 * FAN hardware configuration — functional constants and the (fixed) GPIO
 * assignment.
 */

/* =========================================================================
 * GPIO assignment (fixed at build).
 * ========================================================================= */

#define FAN_PWM_GPIO      1     /* Noctua PWM speed input (25 kHz LEDC) */
#define FAN_RELAY_GPIO    9     /* fan 12 V relay enable */
#define FAN_BUTTON_GPIO   8     /* fan-mode cycle button (push-to-GND) */
#define FAN_LED_GPIO      48    /* onboard RGB status LED (WS2812, RMT) */
#define FAN_DS18B20_GPIO  11    /* 1-wire DS18B20 mirror temperature */

/* Fan controller model identifier — reported in the serial protocol
 * `capabilities`. */
#define DEVICE_NAME "FAN"

/* =========================================================================
 * Fan functional constants — identical across all variants (D7/D9/D14).
 * ========================================================================= */

/* Relay control: active-high (1 = closed). */
#define FAN_RELAY_ACTIVE_LEVEL 1

#define FAN_SPEED_MAX         100    /* user speed at full duty (2200 RPM) */
#define FAN_SPEED_MIN         1      /* user speed at FAN_MIN_PWM_PCT (≈450 RPM) */
#define FAN_DEFAULT_MANUAL_SPEED 60  /* MANUAL speed before the host sets one (D14) */
#define FAN_MIN_PWM_PCT       20     /* Noctua minimum duty (≈450 RPM) */
#define FAN_MAX_PWM_PCT       100    /* full duty (2200 RPM) */
#define FAN_RPM_MIN           450    /* NF-A8 PWM at FAN_MIN_PWM_PCT */
#define FAN_RPM_MAX           2200   /* NF-A8 PWM at FAN_MAX_PWM_PCT */

/* AUTO mode: run at max speed for this long after power-on, then drop to the
 * safety speed (min). Time is measured from boot. */
#define FAN_AUTO_HIGH_DURATION_US  (45 * 60 * 1000000LL)
