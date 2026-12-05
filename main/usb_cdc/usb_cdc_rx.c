/* USB CDC — usb_cdc_rx.c — RX task + receive callback registration. */
#include "usb_cdc.h"
#include "usb_cdc_internal.h"

#include <string.h>

#include "esp_log.h"
#include "sdkconfig.h"

#include "tinyusb_cdc_acm.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "USB_CDC_RX";

/* The RX task stack runs the whole frame path (drain buffer → proto_dispatch →
 * handler), which nests several ~2 KiB buffers on the stack (dispatch body,
 * response out, params). Keep it well above that so a stack overflow cannot
 * corrupt the FreeRTOS scheduler state. */
#define USB_CDC_RX_TASK_STACK_BYTES 16384
#define USB_CDC_RX_TASK_PRIORITY    19   /* below TinyUSB (20), above dispatch work */
#define USB_CDC_RX_TASK_CORE        0

SemaphoreHandle_t usb_cdc_rx_sem;
SemaphoreHandle_t usb_cdc_tx_mutex;

static usb_cdc_rx_fn s_rx_fn;
static void *s_rx_arg;

/* Single RX task — safe to keep this drain buffer off the stack. */
static uint8_t s_rx_buf[CONFIG_TINYUSB_CDC_RX_BUFSIZE];

void usb_cdc_set_rx_callback(usb_cdc_rx_fn cb, void *arg) {
    s_rx_fn = cb;
    s_rx_arg = arg;
}

/* Drain the CDC RX FIFO until empty and forward every chunk to the registered
 * callback.  Breaks early when a connection change arrives mid-drain so the
 * session boundary is applied before any further bytes (A18.2). */
static void usb_cdc_drain(void) {
    size_t received = 0;

    while (tinyusb_cdcacm_read(TINYUSB_CDC_ACM_0, s_rx_buf, sizeof(s_rx_buf), &received) == ESP_OK
           && received > 0) {
        if (s_rx_fn != NULL) {
            s_rx_fn(s_rx_buf, received, s_rx_arg);
        }
        if (usb_cdc_conn_pending()) {
            break;
        }
    }
}

static void usb_cdc_rx_task(void *arg) {
    (void) arg;

    while (true) {
        /* If a TinyUSB teardown has been requested, stop touching TinyUSB and
         * spin here until the reboot (F47).  vTaskDelay(1) actually blocks (a
         * 0-tick delay would only yield, not sleep). */
        if (usb_cdc_rx_should_quiesce()) {
            vTaskDelay(1);
            continue;
        }

        if (xSemaphoreTake(usb_cdc_rx_sem, portMAX_DELAY) == pdTRUE) {
            /* A quiesce request may have arrived while we were blocked. */
            if (usb_cdc_rx_should_quiesce()) {
                continue;
            }
            /* Process any pending connection change, then drain; repeat if a
             * change arrived mid-drain so a new session's bytes are never parsed
             * against stale authorization (A18.1/A18.2). */
            do {
                usb_cdc_process_conn();
                usb_cdc_drain();
            } while (usb_cdc_conn_pending());
        }
    }
}

bool usb_cdc_rx_task_start(void) {
    if (xTaskCreatePinnedToCore(usb_cdc_rx_task, "usb_cdc_rx",
                                USB_CDC_RX_TASK_STACK_BYTES, NULL,
                                USB_CDC_RX_TASK_PRIORITY, NULL,
                                USB_CDC_RX_TASK_CORE) != pdPASS) {
        ESP_LOGE(TAG, "failed to create RX task");
        return false;
    }
    return true;
}
