/*
 * Host stubs for the FAN module unit test: no-op GPIO/LEDC with recorded
 * relay level and PWM duty, a simulated clock, and no-op FreeRTOS primitives.
 */
#include <stdint.h>
#include <stddef.h>

#include "config.h"
#include "fan_profile.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

/* ── recorded hardware state ───────────────────────────────────── */

int g_relay_level = -1;
uint32_t g_ledc_duty = 0;
bool g_gpio_fail = false;
bool g_ledc_fail = false;
int g_gpio_set_level_calls = 0;
int g_ledc_set_duty_calls = 0;

/* ── GPIO stubs ─────────────────────────────────────────────────── */

int gpio_config(const gpio_config_t *cfg) {
    (void) cfg;
    return 0;
}

int gpio_set_level(gpio_num_t gpio_num, uint32_t level) {
    g_gpio_set_level_calls++;
    if (g_gpio_fail) {
        return -1;
    }
    if (gpio_num == (gpio_num_t) fan_profile.hardware.relay_gpio) {
        g_relay_level = (int) level;
    }
    return 0;
}

int g_button_level = 1;   /* released (high) by default */

int gpio_get_level(gpio_num_t gpio_num) {
    (void) gpio_num;
    return g_button_level;
}

/* ── LEDC stubs ─────────────────────────────────────────────────── */

int ledc_timer_config(const ledc_timer_config_t *config) {
    (void) config;
    return 0;
}

int ledc_channel_config(const ledc_channel_config_t *config) {
    (void) config;
    return 0;
}

int ledc_set_duty(ledc_mode_t speed_mode, ledc_channel_t channel, uint32_t duty) {
    (void) speed_mode;
    (void) channel;
    g_ledc_set_duty_calls++;
    if (g_ledc_fail) {
        return -1;
    }
    g_ledc_duty = duty;
    return 0;
}

int ledc_update_duty(ledc_mode_t speed_mode, ledc_channel_t channel) {
    (void) speed_mode;
    (void) channel;
    if (g_ledc_fail) {
        return -1;
    }
    return 0;
}

/* ── esp_timer stub (simulated clock) ───────────────────────────── */

static int64_t s_clock_us = 0;

int64_t esp_timer_get_time(void) {
    return s_clock_us;
}

void stub_fan_set_time(int64_t us) {
    s_clock_us = us;
}

/* Button sample timer: capture the callback so tests can fire a sample. */
static esp_timer_cb_t s_sample_cb;
static void *s_sample_cb_arg;

int esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out) {
    s_sample_cb = args->callback;
    s_sample_cb_arg = NULL;
    if (out != NULL) {
        *out = (esp_timer_handle_t) 1;
    }
    return 0;
}

int esp_timer_start_periodic(esp_timer_handle_t timer, uint64_t period_us) {
    (void) timer;
    (void) period_us;
    return 0;
}

/* Fire one button sample tick (simulates the 5 ms periodic timer). */
void stub_button_sample(void) {
    if (s_sample_cb != NULL) {
        s_sample_cb(s_sample_cb_arg);
    }
}

/* ── FreeRTOS stubs (single-threaded) ───────────────────────────── */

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

void vTaskDelay(TickType_t ticks) {
    (void) ticks;
}
