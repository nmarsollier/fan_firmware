/*
 * Host stubs for the runtime test: the module init functions (fan/buttons/led/
 * ds18b20/usb_cdc/nvs) are stubbed at the hardware-facing boundary so the real
 * setup_init() orchestration (fatal vs non-fatal, USB-readiness) and the real
 * setup_runtime_start() retry + reboot policy are exercised.  No hardware.
 */
#include <stdint.h>
#include <stdbool.h>

#include "esp_err.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "fan.h"
#include "buttons.h"
#include "ds18b20.h"
#include "led.h"
#include "usb_cdc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* ── controllable init results and call flags ──────────────────── */

int g_usb_cdc_init_result = 0;
int g_nvs_init_result = 0;
bool g_fan_init_called = false;
bool g_buttons_init_called = false;
bool g_led_init_called = false;
bool g_ds18b20_init_called = false;

void fan_init(void) { g_fan_init_called = true; }
void buttons_init(void) { g_buttons_init_called = true; }
void led_init(void) { g_led_init_called = true; }
esp_err_t ds18b20_init(void) { g_ds18b20_init_called = true; return 0; }
esp_err_t usb_cdc_init(void) { return g_usb_cdc_init_result; }

esp_err_t nvs_flash_init(void) { return g_nvs_init_result; }
esp_err_t nvs_flash_erase(void) { return 0; }
esp_err_t nvs_flash_deinit(void) { return 0; }

const char *esp_err_to_name(esp_err_t err) {
    (void) err;
    return "ERR";
}

/* ── runtime-tick call-order recording (F12) ────────────────────── */

int g_tick_order[4] = { -1, -1, -1, -1 };
int g_tick_index = 0;

static void record_tick(int id) {
    if (g_tick_index < 4) {
        g_tick_order[g_tick_index++] = id;
    }
}

void fan_update(void)     { record_tick(0); }
void buttons_update(void) { record_tick(1); }
void ds18b20_update(void) { record_tick(2); }
void led_update(void)     { record_tick(3); }

/* ── task creation stub ─────────────────────────────────────────── */

int g_task_create_calls = 0;
int g_task_create_result = 1;   /* pdPASS */
int g_task_create_failures = 0; /* transient: fail this many attempts first */

BaseType_t xTaskCreatePinnedToCore(void *fn, const char *name, uint32_t stack,
                                   void *arg, uint32_t prio, TaskHandle_t *handle,
                                   int core) {
    (void) fn;
    (void) name;
    (void) stack;
    (void) arg;
    (void) prio;
    (void) handle;
    (void) core;
    g_task_create_calls++;
    if (g_task_create_failures > 0) {
        g_task_create_failures--;
        return 0;   /* pdFAIL */
    }
    return g_task_create_result;
}

void vTaskDelay(TickType_t ticks) {
    (void) ticks;
}

TickType_t xTaskGetTickCount(void) {
    return 0;
}

void vTaskDelayUntil(TickType_t *last_wake, TickType_t period) {
    (void) last_wake;
    (void) period;
}

/* ── reboot policy stub ─────────────────────────────────────────── */

int g_restart_calls = 0;

void esp_restart(void) {
    g_restart_calls++;
}
