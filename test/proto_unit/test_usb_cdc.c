/*
 * USB CDC TX unit tests — the absolute TX deadline (F40) and s_tx_failed
 * recovery (A19), over the production usb_cdc_tx.c with a controllable TinyUSB
 * write ring and a simulated tick clock.  No hardware.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "usb_cdc.h"
#include "usb_cdc_internal.h"

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        g_failures++; \
        printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

extern void stub_usb_cdc_reset(void);
extern size_t g_write_queue_bytes;
extern int g_write_queue_calls;
extern int g_write_clear_calls;
extern bool g_mutex_busy;
extern uint32_t g_mutex_hold_ticks;

int main(void) {
    uint8_t data[200];
    memset(data, 0x41, sizeof(data));

    /* F40: the deadline is absolute — with steady 1-byte-per-call progress the
     * send still aborts once the whole attempt exceeds the timeout (the old
     * stall-only check would keep draining forever). */
    stub_usb_cdc_reset();
    g_write_queue_bytes = 1;   /* partial progress, never stalled */
    CHECK(usb_cdc_send_timeout(data, sizeof(data), 100) == false);

    /* A19: after the timeout, s_tx_failed is set and further sends are refused. */
    g_write_queue_bytes = 0xFFFFFFFF;   /* ring now accepts everything */
    CHECK(usb_cdc_send_timeout(data, 4, 100) == false);

    /* A19: usb_cdc_tx_reset clears the FIFO and re-arms; sends recover. */
    usb_cdc_tx_reset();
    CHECK(g_write_clear_calls == 1);
    CHECK(usb_cdc_send_timeout(data, 4, 100) == true);

    /* A normal send completes when the ring accepts the whole buffer at once. */
    stub_usb_cdc_reset();
    g_write_queue_bytes = 0xFFFFFFFF;
    CHECK(usb_cdc_send_timeout(data, 16, 100) == true);

    /* A19: a busy TX mutex makes the send fail (not hang, not silently pass). */
    stub_usb_cdc_reset();
    g_mutex_busy = true;
    g_write_queue_bytes = 0xFFFFFFFF;
    CHECK(usb_cdc_send_timeout(data, 4, 100) == false);

    /* F40: the deadline includes the mutex acquisition — a 10 ms mutex hold
     * already exhausts a 5 ms budget. */
    stub_usb_cdc_reset();
    g_mutex_hold_ticks = 10;
    g_write_queue_bytes = 0xFFFFFFFF;
    CHECK(usb_cdc_send_timeout(data, 4, 5) == false);

    /* F40: a zero budget refuses to start a transmission at all. */
    stub_usb_cdc_reset();
    g_write_queue_bytes = 0xFFFFFFFF;
    CHECK(usb_cdc_send_timeout(data, 4, 0) == false);

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
