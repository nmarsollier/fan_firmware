/* Fan — fan.c — Noctua NF-A8 PWM + 12 V relay.
 *
 * Three modes: OFF, AUTO and MANUAL.  Drives the fan speed input on the profile's
 * fan_pwm_gpio (25 kHz LEDC) and the relay on the profile's relay_gpio.  The LEDC output
 * is inverted in hardware because the MOSFET that drives the fan's
 * open-collector input inverts too: writing a duty of N % makes the fan see
 * N %.
 *
 * Speeds are user units (1..100) throughout; speed_to_pwm_pct() is the single
 * user-speed → PWM transformation (D9).  AUTO runs FAN_SPEED_MAX for the first
 * FAN_AUTO_HIGH_DURATION_US after power-on (measured from boot, never reset by a
 * mode change or a USB connect/disconnect), then FAN_SPEED_MIN.  MANUAL starts at
 * FAN_DEFAULT_MANUAL_SPEED (D14).  The state is shared by the runtime loop, the
 * button and the USB protocol, so mutations, snapshots and getters are serialised
 * by a static mutex (A24); GPIO/LEDC apply failures are reported to the caller
 * (A26).
 */
#include "fan.h"

#include <string.h>

#include "config.h"
#include "fan_profile.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "FAN";

#define FAN_LEDC_SPEED_MODE LEDC_LOW_SPEED_MODE
#define FAN_LEDC_TIMER      LEDC_TIMER_2
#define FAN_LEDC_CHANNEL    LEDC_CHANNEL_2
#define FAN_PWM_FREQ_HZ     25000
#define FAN_PWM_DUTY_RES    LEDC_TIMER_8_BIT
#define FAN_PWM_MAX_DUTY    255
#define FAN_RELAY_SETTLE_MS 20

/* Static mutex: never fails to allocate, so the fan is always synchronised. */
static StaticSemaphore_t s_fan_mutex_buffer;
static SemaphoreHandle_t s_fan_mutex;

static FanMode s_mode = FAN_MODE_AUTO;
static uint8_t s_manual_speed = FAN_DEFAULT_MANUAL_SPEED;
static uint8_t s_effective_speed = 0;
/* A26: true while the last hardware apply failed — the requested state is not
 * confirmed by telemetry (STATE answers ERROR_STATE) and fan_update() retries. */
static bool s_apply_failed = false;

static void fan_lock(void) {
    xSemaphoreTake(s_fan_mutex, portMAX_DELAY);
}

static void fan_unlock(void) {
    xSemaphoreGive(s_fan_mutex);
}

/* Map a user speed (1..FAN_SPEED_MAX) to a PWM duty percent — the single
 * user-speed → PWM transformation (D9). */
static uint8_t speed_to_pwm_pct(uint8_t speed) {
    if (speed <= 0) {
        return 0;
    }
    if (speed >= FAN_SPEED_MAX) {
        return FAN_MAX_PWM_PCT;
    }
    return (uint8_t)(FAN_MIN_PWM_PCT
        + (uint32_t)(FAN_MAX_PWM_PCT - FAN_MIN_PWM_PCT)
          * (speed - FAN_SPEED_MIN) / (FAN_SPEED_MAX - FAN_SPEED_MIN));
}

/* Theoretical RPM from a PWM duty percent. */
static int rpm_from_pwm_pct(uint8_t pwm_pct) {
    if (pwm_pct == 0) {
        return 0;  /* fan off / stopped */
    }
    /* Noctua NF-A8 PWM: 450 RPM at 20 % duty, 2200 RPM at 100 % duty, linear
     * in between. Theoretical until the tachometer is wired. */
    return FAN_RPM_MIN
        + (int)((uint32_t)(FAN_RPM_MAX - FAN_RPM_MIN) * (pwm_pct - FAN_MIN_PWM_PCT))
          / (FAN_MAX_PWM_PCT - FAN_MIN_PWM_PCT);
}

static bool fan_apply_pwm(uint8_t user_speed) {
    uint8_t pwm_pct = speed_to_pwm_pct(user_speed);
    uint32_t duty = (uint32_t)pwm_pct * FAN_PWM_MAX_DUTY / 100;
    if (ledc_set_duty(FAN_LEDC_SPEED_MODE, FAN_LEDC_CHANNEL, duty) != ESP_OK) {
        return false;
    }
    if (ledc_update_duty(FAN_LEDC_SPEED_MODE, FAN_LEDC_CHANNEL) != ESP_OK) {
        return false;
    }
    return true;
}

static bool fan_apply_relay(bool on) {
    return gpio_set_level((gpio_num_t) fan_profile.hardware.relay_gpio,
                          on ? FAN_RELAY_ACTIVE_LEVEL : !FAN_RELAY_ACTIVE_LEVEL) == ESP_OK;
}

static uint8_t fan_auto_speed(void);

/* Apply the current mode + speed to the hardware.  Caller holds the lock. */
static bool fan_apply(void) {
    bool ok = fan_apply_relay(s_mode != FAN_MODE_OFF);
    ok = fan_apply_pwm(s_mode == FAN_MODE_OFF ? 0 : s_effective_speed) && ok;
    s_apply_failed = !ok;
    return ok;
}

/* Set the mode and its effective speed, then apply.  Caller holds the lock. */
static bool apply_mode_locked(FanMode mode) {
    s_mode = mode;
    if (mode == FAN_MODE_OFF) {
        s_effective_speed = 0;
    } else if (mode == FAN_MODE_MANUAL) {
        s_effective_speed = s_manual_speed;
    } else {
        s_effective_speed = fan_auto_speed();
    }
    return fan_apply();
}

/* AUTO user speed: max for the first FAN_AUTO_HIGH_DURATION_US after power-on,
 * then the safety speed (min).  Time is measured from boot, so switching into
 * AUTO later simply picks whichever speed the elapsed time dictates. */
static uint8_t fan_auto_speed(void) {
    return esp_timer_get_time() < FAN_AUTO_HIGH_DURATION_US
           ? FAN_SPEED_MAX : FAN_SPEED_MIN;
}

void fan_init(void) {
    s_fan_mutex = xSemaphoreCreateMutexStatic(&s_fan_mutex_buffer);

    gpio_config_t relay = {
        .pin_bit_mask = 1ULL << fan_profile.hardware.relay_gpio,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&relay));

    ledc_timer_config_t timer = {
        .speed_mode = FAN_LEDC_SPEED_MODE,
        .duty_resolution = FAN_PWM_DUTY_RES,
        .timer_num = FAN_LEDC_TIMER,
        .freq_hz = FAN_PWM_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
        .deconfigure = false,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    ledc_channel_config_t chan = {
        .gpio_num = fan_profile.hardware.fan_pwm_gpio,
        .speed_mode = FAN_LEDC_SPEED_MODE,
        .channel = FAN_LEDC_CHANNEL,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = FAN_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
        .sleep_mode = LEDC_SLEEP_MODE_NO_ALIVE_NO_PD,
        .flags = { .output_invert = 1 },
    };
    ESP_ERROR_CHECK(ledc_channel_config(&chan));

    /* Deterministic relay start: drive the relay OFF first and let the coil and
     * driver settle, then boot in AUTO (which closes it). */
    if (!fan_apply_relay(false)) {
        ESP_LOGW(TAG, "relay settle apply failed");
    }
    vTaskDelay(pdMS_TO_TICKS(FAN_RELAY_SETTLE_MS));

    /* Boot in AUTO. */
    if (!fan_set_mode(FAN_MODE_AUTO)) {
        ESP_LOGW(TAG, "boot AUTO apply failed (will retry)");
    }

    ESP_LOGI(TAG, "PWM GPIO %d @ 25 kHz, relay GPIO %d (active-%s)",
             (int) fan_profile.hardware.fan_pwm_gpio,
             (int) fan_profile.hardware.relay_gpio,
             FAN_RELAY_ACTIVE_LEVEL ? "high" : "low");
}

void fan_update(void) {
    fan_lock();
    bool changed = false;
    if (s_mode == FAN_MODE_AUTO) {
        uint8_t speed = fan_auto_speed();
        if (speed != s_effective_speed) {
            s_effective_speed = speed;
            changed = true;
        }
    }
    /* Re-apply only on a change or a pending recovery — never every tick (A26). */
    if (changed || s_apply_failed) {
        if (!fan_apply()) {
            ESP_LOGW(TAG, "hardware apply failed (will retry)");
        }
    }
    fan_unlock();
}

bool fan_set_mode(FanMode mode) {
    fan_lock();
    bool ok = apply_mode_locked(mode);
    fan_unlock();
    return ok;
}

bool fan_set_speed(uint8_t speed) {
    fan_lock();

    if (speed < FAN_SPEED_MIN) {
        speed = FAN_SPEED_MIN;
    } else if (speed > FAN_SPEED_MAX) {
        speed = FAN_SPEED_MAX;
    }
    s_manual_speed = speed;

    bool ok = true;
    if (s_mode == FAN_MODE_MANUAL) {
        s_effective_speed = s_manual_speed;
        if (s_apply_failed) {
            /* A26.1: a pending failure (e.g. the relay) must not be masked by a
             * partial PWM-only apply — re-apply the whole state to recover it. */
            ok = fan_apply();
        } else {
            ok = fan_apply_pwm(s_effective_speed);
            s_apply_failed = !ok;
        }
    }

    fan_unlock();
    return ok;
}

void fan_cycle_mode(void) {
    fan_lock();

    FanMode next;
    switch (s_mode) {
    case FAN_MODE_AUTO:   next = FAN_MODE_MANUAL; break;
    case FAN_MODE_MANUAL: next = FAN_MODE_OFF; break;
    case FAN_MODE_OFF:    next = FAN_MODE_AUTO; break;
    default:              next = FAN_MODE_AUTO; break;
    }
    if (!apply_mode_locked(next)) {
        ESP_LOGW(TAG, "mode cycle apply failed (will retry)");
    }

    fan_unlock();
}

FanMode fan_get_mode(void) {
    fan_lock();
    FanMode mode = s_mode;
    fan_unlock();
    return mode;
}

bool fan_get_power(void) {
    fan_lock();
    bool power = (s_mode != FAN_MODE_OFF);
    fan_unlock();
    return power;
}

bool fan_apply_failed(void) {
    fan_lock();
    bool failed = s_apply_failed;
    fan_unlock();
    return failed;
}

uint8_t fan_get_effective_speed(void) {
    fan_lock();
    uint8_t speed = s_effective_speed;
    fan_unlock();
    return speed;
}

uint8_t fan_get_manual_speed(void) {
    fan_lock();
    uint8_t speed = s_manual_speed;
    fan_unlock();
    return speed;
}

uint8_t fan_get_intensity_pct(void) {
    fan_lock();
    uint8_t pct = speed_to_pwm_pct(s_effective_speed);
    fan_unlock();
    return pct;
}

int fan_get_rpm(void) {
    fan_lock();
    int rpm = rpm_from_pwm_pct(speed_to_pwm_pct(s_effective_speed));
    fan_unlock();
    return rpm;
}

void fan_get_state(FanState *out) {
    if (out == NULL) {
        return;
    }

    fan_lock();
    out->mode = s_mode;
    out->power = (s_mode != FAN_MODE_OFF);
    out->speed = s_effective_speed;
    out->manual_speed = s_manual_speed;
    out->intensity_pct = speed_to_pwm_pct(s_effective_speed);
    out->rpm = rpm_from_pwm_pct(out->intensity_pct);
    out->apply_failed = s_apply_failed;
    fan_unlock();
}

const char *fan_mode_to_string(FanMode mode) {
    switch (mode) {
    case FAN_MODE_OFF:    return "off";
    case FAN_MODE_AUTO:   return "auto";
    case FAN_MODE_MANUAL: return "manual";
    default:              return "off";
    }
}

bool fan_mode_from_string(const char *s, FanMode *out) {
    if (strcmp(s, "off") == 0)    { *out = FAN_MODE_OFF;    return true; }
    if (strcmp(s, "auto") == 0)   { *out = FAN_MODE_AUTO;   return true; }
    if (strcmp(s, "manual") == 0) { *out = FAN_MODE_MANUAL; return true; }
    return false;
}
