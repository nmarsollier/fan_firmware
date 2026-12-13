/*
 * Runtime unit tests — autonomous startup (A27): the essential fan/button come
 * up, optional components (NVS/LED/DS18B20/USB) never block the fan, USB
 * readiness is reported, task-creation failure is retried a bounded number of
 * times and then reboots (F19), and the fan/button control runs in a separate
 * execution unit from the blocking sensor/LED (F12).  Over the real
 * runtime_setup.c + runtime_loop.c with the module init functions and task
 * creation stubbed.  No hardware.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "runtime.h"
#include "runtime_internal.h"

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        g_failures++; \
        printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

extern int g_usb_cdc_init_result;
extern int g_nvs_init_result;
extern int g_task_create_calls;
extern int g_task_create_result;
extern int g_task_create_failures;
extern int g_restart_calls;
extern int g_tick_order[4];
extern int g_tick_index;
extern bool g_fan_init_called, g_buttons_init_called, g_led_init_called, g_ds18b20_init_called;

int main(void) {
    /* A27: the essential fan/button and the optional components come up, and
     * setup_init() reports USB (the protocol transport) readiness. */
    g_usb_cdc_init_result = 0;
    g_nvs_init_result = 0;
    CHECK(setup_init() == true);
    CHECK(g_fan_init_called && g_buttons_init_called);
    CHECK(g_led_init_called && g_ds18b20_init_called);

    /* A27: a USB transport failure is non-fatal but reports not-ready. */
    g_fan_init_called = g_buttons_init_called = false;
    g_led_init_called = g_ds18b20_init_called = false;
    g_usb_cdc_init_result = -1;
    CHECK(setup_init() == false);
    CHECK(g_fan_init_called && g_buttons_init_called);   /* essential still ran */

    /* A27: an NVS failure is non-fatal (USB readiness is still reported). */
    g_usb_cdc_init_result = 0;
    g_nvs_init_result = -5;                              /* NO_FREE_PAGES */
    CHECK(setup_init() == true);

    /* F19: setup_runtime_start() creates both tasks on the first attempt. */
    g_task_create_calls = 0;
    g_task_create_result = 1;                            /* pdPASS */
    g_task_create_failures = 0;
    g_restart_calls = 0;
    CHECK(setup_runtime_start() == true);
    CHECK(g_task_create_calls == 2);                     /* control + peripheral */

    /* F19: a transient failure is retried and then succeeds. */
    g_task_create_calls = 0;
    g_task_create_result = 1;
    g_task_create_failures = 1;                          /* fail once */
    CHECK(setup_runtime_start() == true);
    CHECK(g_task_create_calls == 3);                     /* control: fail+ok, peripheral: ok */

    /* F19: exhausting every attempt runs the recovery policy (a reboot) and
     * never reports a started runtime. */
    g_task_create_calls = 0;
    g_task_create_result = 0;                            /* pdFAIL */
    g_task_create_failures = 0;
    g_restart_calls = 0;
    CHECK(setup_runtime_start() == false);
    CHECK(g_task_create_calls == 3);                     /* control task bounded retries */
    CHECK(g_restart_calls == 1);                         /* reboot policy executed */

    /* F12: the control tick touches only the fan and button, never the blocking
     * sensor/LED.  This is the structural precondition for temporal isolation:
     * the two live in different tasks, so a blocking ds18b20_update()/led_update()
     * cannot run in the control task's context. */
    g_tick_index = 0;
    runtime_control_tick();
    CHECK(g_tick_index == 2);                            /* fan + button only */
    CHECK(g_tick_order[0] == 0);                         /* fan */
    CHECK(g_tick_order[1] == 1);                         /* button */

    /* F12: the peripheral tick touches only the sensor and LED. */
    g_tick_index = 0;
    runtime_peripheral_tick();
    CHECK(g_tick_index == 2);                            /* sensor + LED only */
    CHECK(g_tick_order[0] == 2);                         /* sensor */
    CHECK(g_tick_order[1] == 3);                         /* LED */

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
