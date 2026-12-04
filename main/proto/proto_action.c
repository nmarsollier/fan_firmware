/* Proto — proto_action.c — RESET and BOOTLOADER: deferred reboot actions.
 *
 * Both share a single pending-action state (independent of the session cache and
 * of proto_session_reset) and the bounded idempotency ring.  A retried
 * (id, cmd, args) replays the recorded result; a reused id with a different
 * command is rejected; a new deferred action while one is pending is rejected
 * with BUSY.
 *
 * The OK ACK is emitted only after the timer is successfully scheduled, and is
 * queued with a bounded drain timeout so it is either delivered or abandoned
 * before the 200 ms reboot fires.  The pending state is held for the whole
 * execution of the deferred action and released only on a recoverable failure
 * (download-prep failure) or by the real reboot.
 */
#include "proto_internal.h"

#include <string.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "soc/rtc_cntl_reg.h"
#include "soc/soc.h"

#include "freertos/FreeRTOS.h"

#include "usb_cdc.h"

static const char *TAG = "PROTO_ACTION";

/* ── pending deferred action ───────────────────────────────────── */

#define PROTO_DEFER_DELAY_US 200000   /* the deferred reboot delay (200 ms) */

static bool s_pending;
static esp_timer_handle_t s_deferred_timer;   /* armed timer, freed on prep-fail */
static int64_t s_deferred_start_us;           /* when the timer was armed */
static portMUX_TYPE s_action_lock = portMUX_INITIALIZER_UNLOCKED;

bool proto_action_pending(void) {
    bool pending;
    portENTER_CRITICAL(&s_action_lock);
    pending = s_pending;
    portEXIT_CRITICAL(&s_action_lock);
    return pending;
}

uint32_t proto_action_tx_timeout_ms(void) {
    int64_t remaining_us;
    portENTER_CRITICAL(&s_action_lock);
    if (!s_pending) {
        portEXIT_CRITICAL(&s_action_lock);
        return PROTO_ACK_SEND_TIMEOUT_MS;
    }
    remaining_us = (s_deferred_start_us + PROTO_DEFER_DELAY_US) - esp_timer_get_time();
    portEXIT_CRITICAL(&s_action_lock);

    if (remaining_us <= 0) {
        return 0;   /* already at/past the reboot; do not start a transmission */
    }
    uint32_t remaining_ms = (uint32_t)(remaining_us / 1000);
    return remaining_ms < PROTO_ACK_SEND_TIMEOUT_MS ? remaining_ms : PROTO_ACK_SEND_TIMEOUT_MS;
}

void proto_action_set_pending(void) {
    portENTER_CRITICAL(&s_action_lock);
    s_pending = true;
    portEXIT_CRITICAL(&s_action_lock);
}

void proto_action_clear_pending(void) {
    portENTER_CRITICAL(&s_action_lock);
    s_pending = false;
    portEXIT_CRITICAL(&s_action_lock);
}

/* ── idempotency + pending admission ───────────────────────────── */

static bool proto_action_admit(uint32_t cmd, uint32_t id,
                               const double *args, uint8_t nargs) {
    uint8_t recorded = 0;
    proto_idem_result_t r = proto_action_lookup(id, cmd, args, nargs, &recorded);
    if (r == PROTO_IDEM_REPLAY) {
        /* A replay/collision/busy may be answered while a deferred action's
         * 200 ms timer is armed, so use the bounded, remaining-time-aware send
         * (F41). */
        proto_send_result_timeout(cmd, id, recorded, proto_action_tx_timeout_ms());
        return false;
    }
    if (r == PROTO_IDEM_COLLISION) {
        proto_send_result_timeout(cmd, id, PROTO_RESULT_INVALID_REQUEST,
                                  proto_action_tx_timeout_ms());
        return false;
    }
    if (proto_action_pending()) {
        proto_send_result_timeout(cmd, id, PROTO_RESULT_BUSY,
                                  proto_action_tx_timeout_ms());
        return false;
    }
    return true;
}

/* Record + send the OK ACK (bounded: the reboot timer is already armed). */
static void proto_action_ok(uint32_t cmd, uint32_t id,
                            const double *args, uint8_t nargs) {
    proto_action_record(id, cmd, args, nargs, PROTO_RESULT_OK);
    proto_send_result_timeout(cmd, id, PROTO_RESULT_OK, proto_action_tx_timeout_ms());
}

/* Record + send a failure result (no reboot pending, no urgency). */
static void proto_action_fail(uint32_t cmd, uint32_t id,
                              const double *args, uint8_t nargs,
                              uint8_t result) {
    proto_action_record(id, cmd, args, nargs, result);
    proto_send_result(cmd, id, result);
}

/* Schedule the deferred-action timer.  Returns false on a create or start
 * failure, having cleared the pending state and freed the timer.  The pending
 * flag is set before arming so the callback can never fire while it is unset. */
static bool proto_defer(void (*cb)(void *), const char *name) {
    esp_timer_handle_t timer = NULL;
    esp_timer_create_args_t targs = { .callback = cb, .name = name };
    if (esp_timer_create(&targs, &timer) != ESP_OK) {
        return false;
    }

    s_deferred_timer = timer;
    s_deferred_start_us = esp_timer_get_time();
    proto_action_set_pending();

    if (esp_timer_start_once(timer, PROTO_DEFER_DELAY_US) != ESP_OK) {
        esp_timer_delete(timer);
        s_deferred_timer = NULL;
        proto_action_clear_pending();
        return false;
    }
    return true;
}

/* ── RESET ──────────────────────────────────────────────────────── */

static void reset_timer_cb(void *arg) {
    (void) arg;
    /* The real reboot releases the pending state; no explicit clear before it. */
    esp_restart();
}

void proto_handle_reset(uint32_t id, const proto_csv_field_t *fields, int n) {
    (void) fields;
    if (n != 2) {
        proto_send_result(PROTO_CMD_RESET, id, PROTO_RESULT_INVALID_REQUEST);
        return;
    }

    double args[4] = {0};
    if (!proto_action_admit(PROTO_CMD_RESET, id, args, 0)) {
        return;
    }
    if (!proto_defer(reset_timer_cb, "proto_reset")) {
        proto_action_fail(PROTO_CMD_RESET, id, args, 0, PROTO_RESULT_ERROR_STATE);
        return;
    }
    proto_action_ok(PROTO_CMD_RESET, id, args, 0);
}

/* ── BOOTLOADER ─────────────────────────────────────────────────── */

static void bootloader_timer_cb(void *arg) {
    (void) arg;
    esp_timer_handle_t timer = s_deferred_timer;
    s_deferred_timer = NULL;

    /* Hold the pending state across the whole download handoff. */
    if (usb_cdc_prepare_download() != ESP_OK) {
        /* TinyUSB may already be uninstalled: a normal reboot restores USB
         * rather than leaving the device permanently inaccessible (D12).  The
         * pending state is released by that reboot. */
        ESP_LOGW(TAG, "download prep failed; rebooting to recover USB");
        if (timer != NULL) {
            esp_timer_delete(timer);
        }
        esp_restart();
        return;
    }
    REG_SET_BIT(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
    esp_restart();
}

void proto_handle_bootloader(uint32_t id, const proto_csv_field_t *fields, int n) {
    (void) fields;
    if (n != 2) {
        proto_send_result(PROTO_CMD_BOOTLOADER, id, PROTO_RESULT_INVALID_REQUEST);
        return;
    }

    double args[4] = {0};
    if (!proto_action_admit(PROTO_CMD_BOOTLOADER, id, args, 0)) {
        return;
    }
    if (!proto_defer(bootloader_timer_cb, "proto_bootloader")) {
        proto_action_fail(PROTO_CMD_BOOTLOADER, id, args, 0, PROTO_RESULT_ERROR_STATE);
        return;
    }
    proto_action_ok(PROTO_CMD_BOOTLOADER, id, args, 0);
}
