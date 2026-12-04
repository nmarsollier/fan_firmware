/*
 * Runtime unit tests — autonomous startup (A27): the essential fan/button come
 * up, optional components (NVS/LED/DS18B20/USB) never block the fan, USB
 * readiness is reported, and task-creation failure is retried a bounded number
 * of times.  Over the real runtime_setup.c + runtime_loop.c with the module
 * init functions and task creation stubbed.  No hardware.
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "runtime.h"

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

    /* A27: setup_runtime_start() retries a transient creation failure. */
    g_task_create_calls = 0;
    g_task_create_result = 0;                            /* pdFAIL */
    CHECK(setup_runtime_start() == false);
    CHECK(g_task_create_calls == 3);                     /* bounded retries */

    /* A27: it succeeds on the first attempt when creation works. */
    g_task_create_calls = 0;
    g_task_create_result = 1;                            /* pdPASS */
    CHECK(setup_runtime_start() == true);
    CHECK(g_task_create_calls == 1);

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
