/* Runtime - runtime_loop.c
 *
 * Purpose: run the periodic board cycle for the buttons and status LEDs.
 */
#include "runtime.h"

#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "buttons.h"
#include "ds18b20.h"
#include "fan.h"
#include "led.h"

static const char *TAG = "RUNTIME_LOOP";

#define MAIN_LOOP_PERIOD_MS     200
#define MAIN_TASK_STACK_SIZE    4096
#define MAIN_TASK_PRIORITY      5

/*
 * Business use case: orchestrate the board's periodic operational cycle.
 *
 * Objective: keep input polling, the mirror sensor read and the status LEDs
 * running at a stable cadence.
 */
static void main_loop_task(void *arg) {
    (void) arg;
    const TickType_t period = pdMS_TO_TICKS(MAIN_LOOP_PERIOD_MS);

    while (true) {
        ds18b20_update();
        fan_update();
        buttons_update();
        led_update();
        vTaskDelay(period);
    }
}

/*
 * Business use case: start the main runtime in the background.
 *
 * Objective: delegate continuous operation to a dedicated FreeRTOS task.  A
 * transient task-creation failure (e.g. a momentary memory shortage) is retried
 * a bounded number of times before giving up, so the device is never left
 * silently running without its periodic cycle (A27).
 */
#define MAIN_TASK_CREATE_ATTEMPTS 3
#define MAIN_TASK_CREATE_RETRY_MS 50

bool setup_runtime_start(void) {
    for (int attempt = 1; attempt <= MAIN_TASK_CREATE_ATTEMPTS; attempt++) {
        if (xTaskCreatePinnedToCore(
                main_loop_task,
                "main_loop",
                MAIN_TASK_STACK_SIZE,
                NULL,
                MAIN_TASK_PRIORITY,
                NULL,
                1) == pdPASS) {  /* CPU 1 — keep sensor I/O (ADC/I2C) off CPU 0 so a
                                  * stuck read never blocks the RX task (CPU 0). */
            return true;
        }
        ESP_LOGW(TAG, "main loop task creation failed (attempt %d/%d)",
                 attempt, MAIN_TASK_CREATE_ATTEMPTS);
        vTaskDelay(pdMS_TO_TICKS(MAIN_TASK_CREATE_RETRY_MS));
    }
    ESP_LOGE(TAG, "failed to create main loop task");
    return false;
}
