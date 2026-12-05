/* USB CDC — usb_cdc_init.c — TinyUSB CDC-ACM device installation. */
#include "usb_cdc.h"
#include "usb_cdc_internal.h"

#include "esp_log.h"
#include "esp_private/usb_phy.h"
#include "freertos/task.h"

#include "tinyusb.h"
#include "tinyusb_cdc_acm.h"
#include "tinyusb_default_config.h"

static const char *TAG = "USB_CDC_INIT";

static usb_cdc_conn_fn s_conn_fn;
static void *s_conn_arg;

/* Connection-change state written by the TinyUSB line-state callback and
 * consumed by the RX task (A18).  The TinyUSB callback never blocks on the
 * session/dispatch; it only records the change and wakes the RX task. */
static portMUX_TYPE s_conn_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile bool s_conn_pending;
static volatile bool s_conn_dtr;
/* A DTR deassert (disconnect) was seen but not yet consumed.  Kept separate from
 * the last DTR so a disconnect followed by a reconnect before the RX task runs
 * still forces a session teardown (A18.1). */
static volatile bool s_disconnect_seen;

/* Quiesce coordination for the TinyUSB teardown (F47).  The timer callback asks
 * the RX task to stop touching TinyUSB and waits for it to acknowledge before
 * uninstalling the driver. */
static volatile bool s_usb_quiescing;
static volatile bool s_usb_quiesced;

/* CDC_EVENT_RX callback — runs in the TinyUSB task context.  It only posts
 * the semaphore so the RX task wakes and drains the FIFO; no CDC API is called
 * from here (flush/read from a callback is explicitly discouraged). */
static void usb_cdc_rx_event(int itf, cdcacm_event_t *event) {
    (void) itf;
    (void) event;
    if (usb_cdc_rx_sem != NULL) {
        xSemaphoreGive(usb_cdc_rx_sem);
    }
}

/* CDC_EVENT_LINE_STATE_CHANGED — the host opened or closed the serial port. */
static void usb_cdc_line_state(int itf, cdcacm_event_t *event) {
    (void) itf;
    bool dtr = event->line_state_changed_data.dtr;

    /* Non-blocking: record the change and wake the RX task, which owns the
     * session/parser/TX reset (A18). */
    portENTER_CRITICAL(&s_conn_lock);
    s_conn_dtr = dtr;
    if (!dtr) {
        s_disconnect_seen = true;   /* preserve the session break (A18.1) */
    }
    s_conn_pending = true;
    portEXIT_CRITICAL(&s_conn_lock);

    if (usb_cdc_rx_sem != NULL) {
        xSemaphoreGive(usb_cdc_rx_sem);
    }
}

bool usb_cdc_conn_pending(void) {
    bool pending;
    portENTER_CRITICAL(&s_conn_lock);
    pending = s_conn_pending;
    portEXIT_CRITICAL(&s_conn_lock);
    return pending;
}

/* Consume and process a pending connection change, in the RX task. */
void usb_cdc_process_conn(void) {
    portENTER_CRITICAL(&s_conn_lock);
    bool pending = s_conn_pending;
    bool disconnect = s_disconnect_seen;
    bool dtr = s_conn_dtr;
    s_conn_pending = false;
    s_disconnect_seen = false;
    portEXIT_CRITICAL(&s_conn_lock);

    if (!pending) {
        return;
    }

    /* Any disconnect (even one already followed by a reconnect) tears the old
     * session: handshake and idempotency cache must not leak across (A18.1). */
    if (disconnect && s_conn_fn != NULL) {
        s_conn_fn(false, s_conn_arg);
    }

    if (dtr) {
        /* Host opened the port — drop any half-sent frame from a previous
         * session before the new session's first byte goes out. */
        usb_cdc_tx_reset();
        if (s_conn_fn != NULL) {
            s_conn_fn(true, s_conn_arg);
        }
    }
}

void usb_cdc_set_conn_callback(usb_cdc_conn_fn cb, void *arg) {
    s_conn_fn = cb;
    s_conn_arg = arg;
}

bool usb_cdc_rx_should_quiesce(void) {
    bool quiescing;
    portENTER_CRITICAL(&s_conn_lock);
    quiescing = s_usb_quiescing;
    if (quiescing) {
        s_usb_quiesced = true;   /* acknowledge, then stop touching TinyUSB */
    }
    portEXIT_CRITICAL(&s_conn_lock);
    return quiescing;
}

bool usb_cdc_quiesce(void) {
    portENTER_CRITICAL(&s_conn_lock);
    s_usb_quiescing = true;
    portEXIT_CRITICAL(&s_conn_lock);

    /* Wake the RX task so it observes the request even if it is idle. */
    if (usb_cdc_rx_sem != NULL) {
        xSemaphoreGive(usb_cdc_rx_sem);
    }

    /* Bounded wait for the RX task to acknowledge.  If it does not confirm, the
     * caller must NOT uninstall TinyUSB (F47).  vTaskDelay(1) blocks for one
     * FreeRTOS tick so the lower-priority RX task is actually scheduled —
     * pdMS_TO_TICKS(1) is 0 at the 100 Hz tick rate, and vTaskDelay(0) only
     * yields to equal-or-higher-priority tasks, never to the RX task. */
    int spins = 0;
    while (!s_usb_quiesced && spins < 100) {
        vTaskDelay(1);
        spins++;
    }
    return s_usb_quiesced;
}

void usb_cdc_quiesce_reset(void) {
    portENTER_CRITICAL(&s_conn_lock);
    s_usb_quiescing = false;
    s_usb_quiesced = false;
    portEXIT_CRITICAL(&s_conn_lock);
}

esp_err_t usb_cdc_init(void) {
    /* Descriptors are left NULL so esp_tinyusb supplies the Kconfig-driven
     * CDC device/configuration/string descriptors (CDC class + custom
     * VID/PID/strings from sdkconfig.defaults). */
    tinyusb_config_t cfg = TINYUSB_DEFAULT_CONFIG();
    /* Keep the TinyUSB task on core 0: the motion task owns core 1 at priority
     * 23 and would starve it.  Priority 20 sits below the motion task (so
     * STOP's RMT teardown never races USB) and above the RX task (19). */
    cfg.task.xCoreID = 0;
    cfg.task.priority = 20;

    usb_cdc_rx_sem = xSemaphoreCreateBinary();
    usb_cdc_tx_mutex = xSemaphoreCreateMutex();
    if (usb_cdc_rx_sem == NULL || usb_cdc_tx_mutex == NULL) {
        ESP_LOGE(TAG, "failed to create sync primitives");
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = tinyusb_driver_install(&cfg);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "tinyusb_driver_install: %s", esp_err_to_name(err));
        return err;
    }
    /* ESP_ERR_INVALID_STATE means the driver is already installed — just init
     * CDC below. */

    tinyusb_config_cdcacm_t acm_cfg = {
        .cdc_port = TINYUSB_CDC_ACM_0,
        .callback_rx = usb_cdc_rx_event,
        .callback_rx_wanted_char = NULL,
        .callback_line_state_changed = usb_cdc_line_state,
        .callback_line_coding_changed = NULL,
    };
    err = tinyusb_cdcacm_init(&acm_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "tinyusb_cdcacm_init: %s", esp_err_to_name(err));
        return err;
    }

    if (!usb_cdc_rx_task_start()) {
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "CDC-ACM serial device started");
    return ESP_OK;
}

esp_err_t usb_cdc_prepare_download(void) {
    /* Stop the RX task from touching TinyUSB before uninstalling the driver.  If
     * the RX task does not confirm, abort — never uninstall while RX/TX may still
     * be using TinyUSB (F47).  The caller (bootloader action) then does a normal
     * reboot to recover (D12). */
    if (!usb_cdc_quiesce()) {
        ESP_LOGE(TAG, "RX task did not quiesce; aborting download prep");
        return ESP_ERR_TIMEOUT;
    }

    esp_err_t err = tinyusb_driver_uninstall();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Unable to stop TinyUSB: %s", esp_err_to_name(err));
        return err;
    }
    // Let the host observe a disconnect before assigning the shared PHY to ROM USB.
    vTaskDelay(pdMS_TO_TICKS(100));
    usb_phy_config_t config = {
        .controller = USB_PHY_CTRL_SERIAL_JTAG,
        .target = USB_PHY_TARGET_INT,
    };
    usb_phy_handle_t phy = NULL;
    err = usb_new_phy(&config, &phy);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Unable to prepare download USB: %s", esp_err_to_name(err));
    }
    // Keep the PHY active across the CPU reset; ROM will take ownership.
    return err;
}
