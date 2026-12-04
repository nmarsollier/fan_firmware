/*
 * USB CDC connection/session lifecycle unit tests — disconnect/reconnect
 * ordering (A18.1) and the quiesce coordination for the TinyUSB teardown (F47),
 * over the production usb_cdc_init.c / usb_cdc_rx.c / usb_cdc_tx.c with
 * TinyUSB/FreeRTOS stubbed.  No hardware.
 */
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>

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

extern void stub_usb_cdc_full_reset(void);
extern void stub_usb_cdc_dtr(bool dtr);
extern bool g_rx_confirms_quiesce;
extern int g_driver_uninstall_calls;

static int g_conn_events[8];
static int g_conn_count = 0;

static void test_conn_fn(bool connected, void *arg) {
    (void) arg;
    if (g_conn_count < 8) {
        g_conn_events[g_conn_count++] = connected ? 1 : 0;
    }
}

int main(void) {
    /* A18.1: a disconnect immediately followed by a reconnect, before the RX
     * task consumes the event, still tears the old session first. */
    stub_usb_cdc_full_reset();
    usb_cdc_init();
    usb_cdc_set_conn_callback(test_conn_fn, NULL);

    stub_usb_cdc_dtr(false);   /* disconnect */
    stub_usb_cdc_dtr(true);    /* reconnect */
    usb_cdc_process_conn();    /* the RX task consumes both changes */

    CHECK(g_conn_count == 2);
    CHECK(g_conn_events[0] == 0);   /* session teardown (disconnect) first */
    CHECK(g_conn_events[1] == 1);   /* parser/TX reset (reconnect) second */

    /* F47: RX confirms the quiesce → download prep proceeds and uninstalls. */
    stub_usb_cdc_full_reset();
    usb_cdc_init();
    g_rx_confirms_quiesce = true;
    CHECK(usb_cdc_prepare_download() == ESP_OK);
    CHECK(g_driver_uninstall_calls == 1);

    /* F47: RX does NOT confirm → download prep aborts, TinyUSB is not uninstalled. */
    stub_usb_cdc_full_reset();
    usb_cdc_init();
    g_rx_confirms_quiesce = false;
    CHECK(usb_cdc_prepare_download() != ESP_OK);
    CHECK(g_driver_uninstall_calls == 0);

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
