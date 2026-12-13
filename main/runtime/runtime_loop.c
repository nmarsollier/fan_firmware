/* Runtime - runtime_loop.c
 *
 * Purpose: run the periodic board cycle — the essential fan/button control in
 * one task, and the secondary sensor/LED in another so a blocking peripheral
 * never delays the control path (F12).
 */
#include "runtime.h"
#include "runtime_internal.h"

#include "esp_log.h"
#include "esp_system.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "buttons.h"
#include "ds18b20.h"
#include "fan.h"
#include "led.h"

static const char *TAG = "RUNTIME_LOOP";

#define MAIN_LOOP_PERIOD_MS            200
#define MAIN_TASK_STACK_SIZE           4096
#define MAIN_CONTROL_TASK_PRIORITY     5
#define MAIN_PERIPHERAL_TASK_PRIORITY  4
#define MAIN_TASK_CORE                 1

/*
 * F12: the essential fan/button control.  It must never wait on a secondary
 * peripheral, so it lives in its own task and only touches the fast fan/button
 * modules.
 */
void runtime_control_tick(void) {
    fan_update();
    buttons_update();
}

/*
 * F12: the secondary sensor read + LED update.  These may block on synchronous
 * 1-wire/RMT transactions (a stuck 1-wire bus waits up to ~1 s on the RMT RX
 * done queue, the LED up to ~100 ms on rmt_tx_wait_all_done).  Isolated in a
 * separate, lower-priority task so none of that delays the control task.
 */
void runtime_peripheral_tick(void) {
    ds18b20_update();
    led_update();
}

static void control_task(void *arg) {
    (void) arg;
    const TickType_t period = pdMS_TO_TICKS(MAIN_LOOP_PERIOD_MS);
    TickType_t last_wake = xTaskGetTickCount();
    while (true) {
        runtime_control_tick();
        vTaskDelayUntil(&last_wake, period);
    }
}

static void peripheral_task(void *arg) {
    (void) arg;
    const TickType_t period = pdMS_TO_TICKS(MAIN_LOOP_PERIOD_MS);
    TickType_t last_wake = xTaskGetTickCount();
    while (true) {
        runtime_peripheral_tick();
        vTaskDelayUntil(&last_wake, period);
    }
}

/*
 * Business use case: start the main runtime in the background.
 *
 * Objective: delegate continuous operation to dedicated FreeRTOS tasks.  A
 * transient task-creation failure is retried a bounded number of times; if every
 * attempt fails the device is rebooted rather than left partially operational
 * (F19).
 */
#define MAIN_TASK_CREATE_ATTEMPTS 3
#define MAIN_TASK_CREATE_RETRY_MS 50

static bool create_task(void (*fn)(void *), const char *name, uint32_t priority) {
    for (int attempt = 1; attempt <= MAIN_TASK_CREATE_ATTEMPTS; attempt++) {
        if (xTaskCreatePinnedToCore(fn, name, MAIN_TASK_STACK_SIZE, NULL,
                                    priority, NULL, MAIN_TASK_CORE) == pdPASS) {
            return true;
        }
        ESP_LOGW(TAG, "%s task creation failed (attempt %d/%d)",
                 name, attempt, MAIN_TASK_CREATE_ATTEMPTS);
        vTaskDelay(pdMS_TO_TICKS(MAIN_TASK_CREATE_RETRY_MS));
    }

    /* F19: a device without its periodic cycle is worse than a controlled reboot.
     * A permanent failure simply reboots again after the next boot's retries. */
    ESP_LOGE(TAG, "%s task creation failed after %d attempts; rebooting",
             name, MAIN_TASK_CREATE_ATTEMPTS);
    esp_restart();
    return false;   /* unreachable on hardware; reached only in the host test */
}

bool setup_runtime_start(void) {
    if (!create_task(control_task, "control", MAIN_CONTROL_TASK_PRIORITY)) {
        return false;
    }
    if (!create_task(peripheral_task, "peripheral", MAIN_PERIPHERAL_TASK_PRIORITY)) {
        return false;
    }
    return true;
}
