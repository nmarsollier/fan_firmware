/*
 * Host stubs for the LED module unit test: controllable RMT (with recorded RGB
 * color), a canned fan mode and sensor-failure flag, a simulated clock, and
 * no-op FreeRTOS primitives.  No hardware.
 */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "fan.h"
#include "ds18b20.h"
#include "driver/rmt_tx.h"
#include "driver/rmt_encoder.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

/* ── controllable inputs ─────────────────────────────────────────── */

FanMode g_led_fan_mode = FAN_MODE_AUTO;
bool g_led_persistent_failure = false;

bool g_rmt_new_channel_fail = false;
bool g_rmt_enable_fail = false;
bool g_rmt_encoder_fail = false;
bool g_rmt_transmit_fail = false;

/* Recorded last transmitted color (GRB payload); -1 = never transmitted. */
int g_rmt_r = -1;
int g_rmt_g = -1;
int g_rmt_b = -1;
int g_rmt_transmit_calls = 0;

/* ── fan / ds18b20 stubs ─────────────────────────────────────────── */

FanMode fan_get_mode(void) {
    return g_led_fan_mode;
}

bool ds18b20_persistent_failure(void) {
    return g_led_persistent_failure;
}

/* ── RMT stubs ───────────────────────────────────────────────────── */

esp_err_t rmt_new_tx_channel(const rmt_tx_channel_config_t *config, rmt_channel_handle_t *ret_chan) {
    (void) config;
    if (g_rmt_new_channel_fail) {
        return -1;
    }
    if (ret_chan != NULL) {
        *ret_chan = (rmt_channel_handle_t) 1;
    }
    return 0;
}

esp_err_t rmt_enable(rmt_channel_handle_t channel) {
    (void) channel;
    return g_rmt_enable_fail ? -1 : 0;
}

esp_err_t rmt_new_bytes_encoder(const rmt_bytes_encoder_config_t *config, rmt_encoder_handle_t *ret_encoder) {
    (void) config;
    if (g_rmt_encoder_fail) {
        return -1;
    }
    if (ret_encoder != NULL) {
        *ret_encoder = (rmt_encoder_handle_t) 1;
    }
    return 0;
}

esp_err_t rmt_transmit(rmt_channel_handle_t channel, rmt_encoder_handle_t encoder,
                       const void *payload, size_t payload_bytes,
                       const rmt_transmit_config_t *config) {
    (void) channel;
    (void) encoder;
    (void) config;
    g_rmt_transmit_calls++;
    if (g_rmt_transmit_fail) {
        return -1;
    }
    /* LED byte order is RGB (this board's clone): payload[0]=r, [1]=g, [2]=b. */
    if (payload != NULL && payload_bytes == 3) {
        const uint8_t *p = (const uint8_t *) payload;
        g_rmt_r = p[0];
        g_rmt_g = p[1];
        g_rmt_b = p[2];
    }
    return 0;
}

esp_err_t rmt_tx_wait_all_done(rmt_channel_handle_t channel, int timeout_ms) {
    (void) channel;
    (void) timeout_ms;
    return 0;
}

/* ── esp_timer stub (simulated clock) ────────────────────────────── */

static int64_t s_clock_us = 0;

int64_t esp_timer_get_time(void) {
    return s_clock_us;
}

void stub_led_set_time(int64_t us) {
    s_clock_us = us;
}

/* ── FreeRTOS stubs (single-threaded) ────────────────────────────── */

SemaphoreHandle_t xSemaphoreCreateMutex(void) {
    return (SemaphoreHandle_t) 1;
}

int xSemaphoreTake(SemaphoreHandle_t sem, TickType_t ticks) {
    (void) sem;
    (void) ticks;
    return pdTRUE;
}

int xSemaphoreGive(SemaphoreHandle_t sem) {
    (void) sem;
    return pdTRUE;
}
