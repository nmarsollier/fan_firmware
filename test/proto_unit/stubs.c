/*
 * Host stubs for the FAN PROTO01 dispatch test: canned fan/ds18b20 state (with
 * call counters for side-effect assertions), and the ESP/CDC primitives the proto
 * layer depends on.  No hardware.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "fan.h"
#include "ds18b20.h"
#include "proto_line.h"
#include "usb_cdc.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_random.h"
#include "nvs.h"
#include "config.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

/* ── FreeRTOS mutex stubs (single-threaded) ────────────────────── */

SemaphoreHandle_t xSemaphoreCreateMutex(void) {
    return (SemaphoreHandle_t) 1;
}

SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *buffer) {
    (void) buffer;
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

/* ── fan stubs ──────────────────────────────────────────────────── */

static FanMode s_mode = FAN_MODE_AUTO;
static uint8_t s_manual_speed = FAN_DEFAULT_MANUAL_SPEED;
int g_fan_set_mode_calls = 0;
int g_fan_set_speed_calls = 0;

bool fan_set_mode(FanMode mode) {
    s_mode = mode;
    g_fan_set_mode_calls++;
    return true;
}

FanMode fan_get_mode(void) {
    return s_mode;
}

bool fan_set_speed(uint8_t speed) {
    s_manual_speed = speed;
    g_fan_set_speed_calls++;
    return true;
}

uint8_t fan_get_manual_speed(void) {
    return s_manual_speed;
}

uint8_t fan_get_effective_speed(void) {
    return s_mode == FAN_MODE_OFF ? 0 : (s_mode == FAN_MODE_MANUAL ? s_manual_speed : 100);
}

bool fan_get_power(void) {
    return s_mode != FAN_MODE_OFF;
}

bool g_fan_apply_failed = false;

bool fan_apply_failed(void) {
    return g_fan_apply_failed;
}

int fan_get_rpm(void) {
    return s_mode == FAN_MODE_OFF ? 0 : 2200;
}

void fan_get_state(FanState *out) {
    if (out == NULL) {
        return;
    }
    out->mode = s_mode;
    out->power = (s_mode != FAN_MODE_OFF);
    out->speed = fan_get_effective_speed();
    out->manual_speed = s_manual_speed;
    out->intensity_pct = (s_mode == FAN_MODE_OFF) ? 0 : 100;
    out->rpm = fan_get_rpm();
    out->apply_failed = g_fan_apply_failed;
}

/* Reset the canned fan state (a fresh boot: AUTO, manual speed default 60). */
void stub_fan_reset(void) {
    s_mode = FAN_MODE_AUTO;
    s_manual_speed = FAN_DEFAULT_MANUAL_SPEED;
}

/* ── ds18b20 stubs ──────────────────────────────────────────────── */

bool g_mirror_present = true;
bool g_mirror_valid = true;
float g_mirror_c = 22.5f;

bool ds18b20_is_present(void) {
    return g_mirror_present;
}

bool ds18b20_reading_valid(void) {
    return g_mirror_valid;
}

float ds18b20_get_temperature_c(void) {
    return g_mirror_c;
}

bool ds18b20_persistent_failure(void) {
    return false;  /* not exercised by the proto dispatch test */
}

void ds18b20_get_state(Ds18b20State *out) {
    if (out == NULL) {
        return;
    }
    out->present = g_mirror_present;
    out->valid = g_mirror_valid;
    out->temperature_c = g_mirror_c;
    out->persistent_failure = false;
}

/* ── esp_restart / esp_reset_reason ─────────────────────────────── */

int g_reset_calls = 0;
static esp_reset_reason_t s_reset_reason = ESP_RST_POWERON;

void esp_restart(void) {
    g_reset_calls++;
}

esp_reset_reason_t esp_reset_reason(void) {
    return s_reset_reason;
}

void stub_set_reset_reason(esp_reset_reason_t r) {
    s_reset_reason = r;
}

/* ── esp_random ─────────────────────────────────────────────────── */

uint32_t esp_random(void) {
    return 0xDEADBEEFu;
}

/* ── nvs stubs ──────────────────────────────────────────────────── */

static uint32_t s_nvs_rev = 0;

void stub_nvs_reset(void) {
    s_nvs_rev = 0;
}

int nvs_open(const char *name, int mode, nvs_handle_t *out) {
    (void) name;
    (void) mode;
    if (out != NULL) {
        *out = 1;
    }
    return 0;
}

int nvs_get_u32(nvs_handle_t handle, const char *key, uint32_t *out) {
    (void) handle;
    (void) key;
    if (out != NULL) {
        *out = s_nvs_rev;
    }
    return 0;
}

int nvs_set_u32(nvs_handle_t handle, const char *key, uint32_t value) {
    (void) handle;
    (void) key;
    s_nvs_rev = value;
    return 0;
}

int nvs_commit(nvs_handle_t handle) {
    (void) handle;
    return 0;
}

void nvs_close(nvs_handle_t handle) {
    (void) handle;
}

/* ── usb_cdc stubs ──────────────────────────────────────────────── */

#define STUB_MAX_RESPONSES 64
static char s_responses[STUB_MAX_RESPONSES][PROTO_MAX_LINE + 2];
static int s_response_count;
bool g_usb_send_fail = false;

static bool stub_queue_send(const uint8_t *data, size_t len) {
    if (g_usb_send_fail) {
        return false;
    }
    if (len + 1 > sizeof(s_responses[0]) || s_response_count >= STUB_MAX_RESPONSES) {
        return false;
    }
    memcpy(s_responses[s_response_count], data, len);
    s_responses[s_response_count][len] = '\0';
    s_response_count++;
    return true;
}

bool usb_cdc_send(const uint8_t *data, size_t len) {
    return stub_queue_send(data, len);
}

bool usb_cdc_send_timeout(const uint8_t *data, size_t len, uint32_t timeout_ms) {
    (void) timeout_ms;
    return stub_queue_send(data, len);
}

bool g_conn_pending = false;

bool usb_cdc_conn_pending(void) {
    return g_conn_pending;
}

const char *stub_response_at(int i) {
    return (i >= 0 && i < s_response_count) ? s_responses[i] : "";
}

const char *stub_response(void) {
    return s_response_count > 0 ? s_responses[s_response_count - 1] : "";
}

int stub_response_count(void) {
    return s_response_count;
}

void stub_response_clear(void) {
    s_response_count = 0;
}

bool g_download_fail = false;
int g_download_calls = 0;
bool g_pending_during_prep = false;

extern bool proto_action_pending(void);

esp_err_t usb_cdc_prepare_download(void) {
    g_download_calls++;
    /* Capture the pending flag while the download handoff runs, so the test can
     * assert it is held (not cleared prematurely) during execution. */
    g_pending_during_prep = proto_action_pending();
    return g_download_fail ? -1 : 0;
}

/* ── esp_timer stubs ────────────────────────────────────────────── */

int g_timer_create_calls = 0;
int g_timer_start_calls = 0;
int g_timer_delete_calls = 0;
bool g_timer_create_fail = false;
bool g_timer_start_fail = false;

static esp_timer_cb_t s_cb;
static void *s_cb_arg;

int esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out) {
    g_timer_create_calls++;
    if (g_timer_create_fail) {
        return -1;
    }
    s_cb = args->callback;
    s_cb_arg = NULL;
    if (out != NULL) {
        *out = (esp_timer_handle_t) 1;
    }
    return 0;
}

int esp_timer_start_once(esp_timer_handle_t timer, uint64_t timeout_us) {
    (void) timer;
    (void) timeout_us;
    g_timer_start_calls++;
    if (g_timer_start_fail) {
        return -1;
    }
    return 0;
}

int esp_timer_delete(esp_timer_handle_t timer) {
    (void) timer;
    g_timer_delete_calls++;
    return 0;
}

static int64_t s_clock_us = 0;

int64_t esp_timer_get_time(void) {
    return s_clock_us;
}

void stub_set_time(int64_t us) {
    s_clock_us = us;
}

/* Fire the currently-armed deferred timer (simulates the one-shot expiring). */
void stub_fire_deferred(void) {
    esp_timer_cb_t cb = s_cb;
    void *arg = s_cb_arg;
    s_cb = NULL;
    s_cb_arg = NULL;
    if (cb != NULL) {
        cb(arg);
    }
}
