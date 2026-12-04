/* USB CDC — usb_cdc_tx.c — frame transmission to the host. */
#include "usb_cdc.h"
#include "usb_cdc_internal.h"

#include "esp_log.h"
#include "tinyusb_cdc_acm.h"
#include "class/cdc/cdc_device.h"   /* tud_cdc_n_write_clear */

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "USB_CDC_TX";

/* Give up queueing a frame if the host stops draining the CDC ring for this
 * long.  A command response is small and sent rarely, so this only trips when
 * the host has gone away. */
#define USB_CDC_TX_TIMEOUT_MS 1000

/* Set when a frame was only partially queued (the host stopped draining before
 * the whole frame got into the CDC ring).  The stream is then desynchronised:
 * the next frame would be read as the tail of the incomplete one, so further
 * sends are refused until the host reconnects and usb_cdc_tx_reset() clears
 * both the flag and the residual bytes in the FIFO. */
static bool s_tx_failed = false;

void usb_cdc_tx_reset(void) {
    if (usb_cdc_tx_mutex == NULL) {
        return;
    }

    /* The RX task is the sole owner of the TX mutex (all sends and this reset run
     * in it), so the mutex is never contended here: take it without a bounded
     * timeout and the reset is always effective (A19).  Clearing the FIFO mid-send
     * cannot happen because the reset runs before the drain, not during a send. */
    xSemaphoreTake(usb_cdc_tx_mutex, portMAX_DELAY);
    tud_cdc_n_write_clear(TINYUSB_CDC_ACM_0);
    s_tx_failed = false;
    xSemaphoreGive(usb_cdc_tx_mutex);
}

bool usb_cdc_send_timeout(const uint8_t *data, size_t len, uint32_t timeout_ms) {
    if (data == NULL || len == 0) {
        return false;
    }

    if (usb_cdc_tx_mutex == NULL) {
        return false;
    }

    /* A zero budget means "do not start a transmission" (F40). */
    if (timeout_ms == 0) {
        return false;
    }

    /* The absolute deadline covers the whole attempt, including the mutex
     * acquisition, partial writes and the final flush (F40). */
    const TickType_t start = xTaskGetTickCount();
    const TickType_t timeout_ticks = pdMS_TO_TICKS(timeout_ms);

    /* Bound the mutex acquisition to the remaining budget, never a fixed 10 ms
     * that could exceed a small budget (F40). */
    uint32_t mutex_ms = timeout_ms < 10 ? timeout_ms : 10;
    if (xSemaphoreTake(usb_cdc_tx_mutex, pdMS_TO_TICKS(mutex_ms)) != pdTRUE) {
        return false;
    }

    /* s_tx_failed is read/written under the TX mutex (A19).  Once set, further
     * sends are refused until a reconnect runs usb_cdc_tx_reset(). */
    if (s_tx_failed) {
        xSemaphoreGive(usb_cdc_tx_mutex);
        return false;
    }

    size_t off = 0;
    while (off < len) {
        /* Check the deadline before each write so a transmission is never
         * started once the budget is exhausted (F40). */
        if ((TickType_t)(xTaskGetTickCount() - start) >= timeout_ticks) {
            s_tx_failed = true;
            break;
        }
        size_t queued = tinyusb_cdcacm_write_queue(TINYUSB_CDC_ACM_0, data + off, len - off);
        off += queued;
        if (off == len) {
            break;
        }
        tinyusb_cdcacm_write_flush(TINYUSB_CDC_ACM_0, 0);
        vTaskDelay(pdMS_TO_TICKS(1));
    }

    tinyusb_cdcacm_write_flush(TINYUSB_CDC_ACM_0, 0);

    xSemaphoreGive(usb_cdc_tx_mutex);
    return off == len;
}

bool usb_cdc_send(const uint8_t *data, size_t len) {
    return usb_cdc_send_timeout(data, len, USB_CDC_TX_TIMEOUT_MS);
}
