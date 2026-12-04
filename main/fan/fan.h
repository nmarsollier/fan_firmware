#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * Fan subsystem — Noctua NF-A8 PWM with a 12 V relay.
 *
 * Three modes: OFF (relay off), AUTO (max user speed for the first 45 minutes
 * after power-on, then min) and MANUAL (speed set by the client, default 60).
 * The speed input is driven with a 25 kHz PWM through an open-drain N-MOSFET.
 * RPM is a theoretical estimate derived from the PWM duty (tachometer not wired).
 *
 * Speeds are expressed in **user units** (1..100) throughout; the single
 * user-speed → PWM transformation lives in speed_to_pwm_pct().  The fan state is
 * shared by the runtime loop, the local button and the USB protocol, so all
 * mutations, the coherent snapshot and the getters are serialised by an internal
 * mutex (a static mutex, so it cannot fail — A24).
 */

typedef enum {
    FAN_MODE_OFF = 0,
    FAN_MODE_AUTO,
    FAN_MODE_MANUAL,
} FanMode;

/* Coherent snapshot of the fan, read in one critical section (A03/A16). */
typedef struct {
    FanMode mode;
    bool power;          /* relay on ⇔ mode != OFF */
    uint8_t speed;       /* effective user speed 0..100 */
    uint8_t manual_speed; /* remembered user speed 1..100 */
    uint8_t intensity_pct; /* current PWM duty 0..100 */
    int rpm;             /* theoretical RPM 0..2200 */
    bool apply_failed;   /* last hardware apply failed, pending recovery (A26) */
} FanState;

void fan_init(void);

/* Periodic update — refreshes the AUTO speed (time-based). */
void fan_update(void);

/* Set the mode.  Returns false if the GPIO/LEDC apply failed (A26). */
bool fan_set_mode(FanMode mode);
FanMode fan_get_mode(void);

/* Manual speed (1..100); applied immediately in MANUAL, remembered otherwise.
 * Returns false if the apply failed (A26). */
bool fan_set_speed(uint8_t speed);
uint8_t fan_get_manual_speed(void);

/* Advance the mode in the cycle AUTO → MANUAL → OFF → AUTO, atomically (A25). */
void fan_cycle_mode(void);

/* Effective user speed 0..100 (0 when off, computed in AUTO, manual in MANUAL). */
uint8_t fan_get_effective_speed(void);

/* PWM intensity 0..100 (0 when off, ~20..100 when running). */
uint8_t fan_get_intensity_pct(void);

/* Relay state: on in every mode except OFF. */
bool fan_get_power(void);

/* True while the last hardware apply failed and is pending recovery.  The STATE
 * telemetry reports ERROR_STATE (never a confirmed success) while this is set
 * (A26). */
bool fan_apply_failed(void);

/* Estimated fan RPM derived from the PWM duty (0 when off, 450..2200 running). */
int fan_get_rpm(void);

/* Coherent snapshot under the fan lock. */
void fan_get_state(FanState *out);

/* "off" | "auto" | "manual". */
const char *fan_mode_to_string(FanMode mode);
/* Parse a mode string; returns false on an unknown value. */
bool fan_mode_from_string(const char *s, FanMode *out);
