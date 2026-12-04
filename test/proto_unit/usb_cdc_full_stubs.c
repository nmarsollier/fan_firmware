/*
 * Host stubs for the full USB CDC connection/RX cycle test: TinyUSB driver
 * install/uninstall, a CDC-ACM init that captures the line-state callback, a
 * controllable RX FIFO and TX ring, and no-op FreeRTOS primitives with a
 * simulated tick clock.  Exercises the production usb_cdc_init.c / usb_cdc_rx.c /
 * usb_cdc_tx.c against only these dependencies.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#include "usb_cdc_internal.h"
#include "tinyusb.h"
#include "tinyusb_cdc_acm.h"
#include "class/cdc/cdc_device.h"
#include "esp_private/usb_phy.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

/* usb_cdc_rx_sem / usb_cdc_tx_mutex are declared extern in usb_cdc_internal.h and
 * defined by the production usb_cdc_rx.c that this test links against. */

/* ── TinyUSB driver ────────────────────────────────────────────── */

int g_driver_install_calls = 0;
int g_driver_uninstall_calls = 0;

esp_err_t tinyusb_driver_install(const tinyusb_config_t *config) {
    (void) config;
    g_driver_install_calls++;
    return ESP_OK;
}

esp_err_t tinyusb_driver_uninstall(void) {
    g_driver_uninstall_calls++;
    return ESP_OK;
}

/* ── CDC-ACM init / read (capture the line-state callback) ──────── */

static tinyusb_cdcacm_callback_t s_captured_line_state;

esp_err_t tinyusb_cdcacm_init(const tinyusb_config_cdcacm_t *acm_cfg) {
    s_captured_line_state = acm_cfg->callback_line_state_changed;
    return ESP_OK;
}

/* Controllable RX FIFO: the test preloads bytes that read() returns once. */
static uint8_t s_rx_fifo[256];
static size_t s_rx_fifo_len = 0;

void stub_usb_cdc_push_rx(const uint8_t *data, size_t len) {
    if (len > sizeof(s_rx_fifo)) {
        len = sizeof(s_rx_fifo);
    }
    memcpy(s_rx_fifo, data, len);
    s_rx_fifo_len = len;
}

esp_err_t tinyusb_cdcacm_read(tinyusb_cdcacm_itf_t itf,
                              uint8_t *out_buf, size_t out_size, size_t *bytes_read) {
    (void) itf;
    if (s_rx_fifo_len == 0) {
        *bytes_read = 0;
        return ESP_OK;
    }
    size_t n = s_rx_fifo_len < out_size ? s_rx_fifo_len : out_size;
    memcpy(out_buf, s_rx_fifo, n);
    s_rx_fifo_len = 0;
    *bytes_read = n;
    return ESP_OK;
}

/* ── CDC-ACM TX ring ───────────────────────────────────────────── */

size_t g_write_queue_bytes = 0;
int g_write_clear_calls = 0;

size_t tinyusb_cdcacm_write_queue(tinyusb_cdcacm_itf_t itf,
                                  const uint8_t *in_buf, size_t in_size) {
    (void) itf;
    (void) in_buf;
    if (g_write_queue_bytes == 0) {
        return 0;
    }
    return in_size < g_write_queue_bytes ? in_size : g_write_queue_bytes;
}

int tinyusb_cdcacm_write_flush(tinyusb_cdcacm_itf_t itf, uint32_t timeout_ms) {
    (void) itf;
    (void) timeout_ms;
    return ESP_OK;
}

void tud_cdc_n_write_clear(uint8_t itf) {
    (void) itf;
    g_write_clear_calls++;
}

/* ── USB PHY ───────────────────────────────────────────────────── */

esp_err_t usb_new_phy(const usb_phy_config_t *config, usb_phy_handle_t *handle) {
    (void) config;
    if (handle != NULL) {
        *handle = (usb_phy_handle_t) 1;
    }
    return ESP_OK;
}

/* ── FreeRTOS (simulated clock) ────────────────────────────────── */

static uint32_t s_ticks = 0;
bool g_rx_confirms_quiesce = true;

TickType_t xTaskGetTickCount(void) {
    return (TickType_t) s_ticks;
}

void vTaskDelay(TickType_t ticks) {
    s_ticks += (uint32_t) ticks;
    /* Simulate the RX task running during the quiesce wait: it checks and
     * acknowledges a pending quiesce request, as the real RX task loop would. */
    if (g_rx_confirms_quiesce) {
        usb_cdc_rx_should_quiesce();
    }
}

SemaphoreHandle_t xSemaphoreCreateBinary(void) {
    return (SemaphoreHandle_t) 1;
}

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

int xTaskCreatePinnedToCore(void *fn, const char *name, uint32_t stack,
                            void *arg, uint32_t prio, TaskHandle_t *handle, int core) {
    (void) fn;
    (void) name;
    (void) stack;
    (void) arg;
    (void) prio;
    (void) handle;
    (void) core;
    return pdPASS;   /* the RX task body is never run on the host */
}

/* ── test hooks ────────────────────────────────────────────────── */

void stub_usb_cdc_full_reset(void) {
    g_driver_install_calls = 0;
    g_driver_uninstall_calls = 0;
    g_write_queue_bytes = 0;
    g_write_clear_calls = 0;
    s_rx_fifo_len = 0;
    s_captured_line_state = NULL;
    s_ticks = 0;
    g_rx_confirms_quiesce = true;
    usb_cdc_quiesce_reset();
    usb_cdc_rx_sem = (SemaphoreHandle_t) 1;
    usb_cdc_tx_mutex = (SemaphoreHandle_t) 1;
}

/* Invoke the captured TinyUSB line-state callback (simulates a DTR change). */
void stub_usb_cdc_dtr(bool dtr) {
    if (s_captured_line_state == NULL) {
        return;
    }
    cdcacm_event_t event = { .line_state_changed_data = { .dtr = dtr } };
    s_captured_line_state(0, &event);
}
