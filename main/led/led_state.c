/* Led — led_state.c
 *
 * Purpose: apply LED state transitions (red / green / blue / beacon).
 *
 * Internal helper called exclusively from led_update(); other modules must
 * never call led_set_state() directly.  A state is only marked applied once its
 * RMT transmission (or beacon animation) is actually queued (A12).
 */
#include "led_internal.h"

#include "esp_err.h"
#include "esp_log.h"

/* ── Shared state ──────────────────────────────────────────── */

LedState led_current_state = LED_STATE_AUTO;

static const char *TAG = "LED";

/* Persistent transmit buffer: rmt_transmit() may encode the data after the call
 * returns, so the buffer must outlive led_set_color() — a stack array would be
 * dead by then. */
static uint8_t s_rgb[3];

/* Set when a transmission did not finish within the wait window.  While set,
 * s_rgb may still be in use by RMT, so no further transmission is started until
 * the channel reports completion. */
static bool s_pending;

/* A32: set when the current state's color/animation could not be applied, so
 * led_set_state() retries on the next led_update() even though the logical
 * state is unchanged. */
static bool s_apply_failed;

void led_mark_unapplied(void) {
    s_apply_failed = true;
}

bool led_set_color(uint8_t r, uint8_t g, uint8_t b) {
    /* If any of the handles is NULL the LED was never brought up; no-op. */
    if (led_mutex == NULL || led_tx_chan == NULL || led_encoder == NULL) {
        return false;
    }
    if (xSemaphoreTake(led_mutex, portMAX_DELAY) != pdTRUE) {
        return false;
    }

    /* If the previous transmission is still pending, wait for it before reusing
     * s_rgb (RMT may still be encoding from it). */
    if (s_pending) {
        if (rmt_tx_wait_all_done(led_tx_chan, 0) != ESP_OK) {
            xSemaphoreGive(led_mutex);
            return false;
        }
        s_pending = false;
    }

    s_rgb[0] = r;   /* LED byte order is RGB (this board's clone) */
    s_rgb[1] = g;
    s_rgb[2] = b;

    rmt_transmit_config_t tx_conf = { .loop_count = 0 };
    esp_err_t err = rmt_transmit(led_tx_chan, led_encoder, s_rgb, sizeof(s_rgb), &tx_conf);
    bool queued = (err == ESP_OK);
    if (err == ESP_OK) {
        /* A WS2812 frame is ~30 µs, so 100 ms is effectively "until done". */
        err = rmt_tx_wait_all_done(led_tx_chan, 100);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "led wait incomplete: %s", esp_err_to_name(err));
            /* The transmission is still pending — protect s_rgb from reuse. */
            s_pending = true;
        }
    } else {
        ESP_LOGW(TAG, "rmt_transmit failed: %s", esp_err_to_name(err));
    }

    xSemaphoreGive(led_mutex);
    /* Applied if the frame was queued; a pending completion is still applied. */
    return queued;
}

void led_set_state(LedState state) {
    if (state == led_current_state && !s_apply_failed) {
        return;
    }

    /* Apply the new state first.  Only on success do we stop the old beacon and
     * update the state, so a failed RMT transmit keeps the previous state (and
     * its beacon) intact for the next retry (A32). */
    bool applied = false;
    switch (state) {
    case LED_STATE_OFF:
        applied = led_set_color(LED_OFF_R, LED_OFF_G, LED_OFF_B);
        break;
    case LED_STATE_AUTO:
        applied = led_set_color(LED_AUTO_R, LED_AUTO_G, LED_AUTO_B);
        break;
    case LED_STATE_MANUAL:
        applied = led_set_color(LED_MANUAL_R, LED_MANUAL_G, LED_MANUAL_B);
        break;
    case LED_STATE_ERROR:
        applied = led_beacon_start();
        break;
    }

    if (!applied) {
        s_apply_failed = true;
        return;
    }

    s_apply_failed = false;
    if (state != LED_STATE_ERROR) {
        led_beacon_stop();
    }
    led_current_state = state;
}
