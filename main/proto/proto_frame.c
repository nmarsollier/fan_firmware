/* Proto — proto_frame.c — CSV line framing over the CDC byte stream.
 *
 * The frame parser assembles LF-terminated lines incrementally (a USB read is
 * never a message boundary), drops CR immediately before LF, and delivers the
 * buffered prefix of a failed line so the dispatcher can still correlate by
 * cmd/id before discarding the rest.  A partial line idle past
 * PROTO_RX_STUCK_US is abandoned so its continuation is never read as a new
 * command.  No new tasks: this runs in the existing CDC RX callback.
 */
#include "proto_internal.h"

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "usb_cdc.h"

static const char *TAG = "PROTO_FRAME";

/* Drop a partial line that fails to complete within this window. */
#define PROTO_RX_STUCK_US 1000000

static proto_line_parser_t s_parser;
static int64_t s_progress_us;

/* Called by proto_line_feed for each complete or failed line. */
static void proto_on_line(const char *line, bool valid) {
    /* A connection change arrived while feeding: stop dispatching, the remaining
     * lines in this chunk belong to a new session whose boundary the RX task
     * will apply before any further bytes (A18.2). */
    if (usb_cdc_conn_pending()) {
        return;
    }
    if (valid) {
        proto_dispatch_line(line);
    } else {
        proto_dispatch_malformed(line);
    }
}

void proto_feed(const uint8_t *data, size_t len) {
    /* The RX task owns the parser and the session transitions (A18): the TinyUSB
     * connection callback only records a change and wakes this task, so no lock
     * is held across the dispatch. */
    if (s_parser.len > 0
        && (esp_timer_get_time() - s_progress_us) > PROTO_RX_STUCK_US) {
        proto_line_abandon(&s_parser);
    }
    s_progress_us = esp_timer_get_time();

    proto_line_feed(&s_parser, data, len, proto_on_line);
}

/* Drop any half-received line.  Called on host reconnect so a line split across
 * the old and new sessions cannot be completed by the new bytes.  Runs in the
 * RX task, the same context as proto_feed(). */
void proto_frame_reset(void) {
    proto_line_reset(&s_parser);
}

void proto_send_line(const char *line) {
    if (line == NULL) {
        return;
    }
    size_t len = strlen(line);
    if (len == 0 || len > PROTO_MAX_LINE) {
        ESP_LOGW(TAG, "refusing to send %u-byte line", (unsigned) len);
        return;
    }

    char buf[PROTO_MAX_LINE + 2];
    memcpy(buf, line, len);
    buf[len] = '\n';

    /* Centralized transmission policy (F41): while a deferred action is pending
     * its 200 ms reboot is armed, so every response is queued with a bounded
     * timeout capped by the time remaining before the reboot — never the full
     * 1000 ms default. */
    bool ok = proto_action_pending()
        ? usb_cdc_send_timeout((const uint8_t *) buf, len + 1, proto_action_tx_timeout_ms())
        : usb_cdc_send((const uint8_t *) buf, len + 1);

    if (!ok) {
        ESP_LOGW(TAG, "failed to queue %u-byte line", (unsigned) (len + 1));
    }
}

void proto_send_result(uint32_t cmd, uint32_t id, uint8_t result) {
    char buf[PROTO_RESPONSE_BUF_SIZE];
    proto_csv_writer_t w;
    proto_csv_writer_init(&w, buf, sizeof(buf));
    proto_csv_writer_append(&w, "%lu,%lu,%u",
                            (unsigned long) cmd, (unsigned long) id,
                            (unsigned) result);
    proto_send_writer(&w);
}

void proto_send_result_timeout(uint32_t cmd, uint32_t id, uint8_t result,
                               uint32_t timeout_ms) {
    char buf[PROTO_RESPONSE_BUF_SIZE];
    proto_csv_writer_t w;
    proto_csv_writer_init(&w, buf, sizeof(buf));
    proto_csv_writer_append(&w, "%lu,%lu,%u",
                            (unsigned long) cmd, (unsigned long) id,
                            (unsigned) result);
    if (w.overflow) {
        ESP_LOGW(TAG, "refusing to send an over-long response");
        return;
    }
    size_t len = strlen(buf);
    char line[PROTO_MAX_LINE + 2];
    memcpy(line, buf, len);
    line[len] = '\n';
    if (!usb_cdc_send_timeout((const uint8_t *) line, len + 1, timeout_ms)) {
        ESP_LOGW(TAG, "failed to queue %u-byte line", (unsigned) (len + 1));
    }
}

void proto_send_writer(proto_csv_writer_t *w) {
    if (w->overflow) {
        ESP_LOGW(TAG, "refusing to send an over-long response");
        return;
    }
    proto_send_line(w->buf);
}
