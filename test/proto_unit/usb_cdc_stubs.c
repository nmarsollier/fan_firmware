/*
 * Host stubs for the USB CDC TX deadline test: a controllable TinyUSB write
 * ring (bytes-per-call), a simulated FreeRTOS tick clock, and no-op mutexes.
 * Exercises the production usb_cdc_tx.c against only these dependencies.
 */
#include <stdint.h>
#include <stddef.h>

#include "usb_cdc_internal.h"
#include "tinyusb_cdc_acm.h"
#include "class/cdc/cdc_device.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

SemaphoreHandle_t usb_cdc_tx_mutex;

/* ── controllable TinyUSB write ring ───────────────────────────── */

size_t g_write_queue_bytes = 0;   /* bytes accepted per call (0 = ring full) */
int g_write_queue_calls = 0;
int g_write_flush_calls = 0;
int g_write_clear_calls = 0;

size_t tinyusb_cdcacm_write_queue(tinyusb_cdcacm_itf_t itf,
                                  const uint8_t *in_buf, size_t in_size) {
    (void) itf;
    (void) in_buf;
    g_write_queue_calls++;
    if (g_write_queue_bytes == 0) {
        return 0;   /* ring full, no progress */
    }
    return in_size < g_write_queue_bytes ? in_size : g_write_queue_bytes;
}

int tinyusb_cdcacm_write_flush(tinyusb_cdcacm_itf_t itf, uint32_t timeout_ms) {
    (void) itf;
    (void) timeout_ms;
    g_write_flush_calls++;
    return 0;
}

void tud_cdc_n_write_clear(uint8_t itf) {
    (void) itf;
    g_write_clear_calls++;
}

/* ── simulated FreeRTOS tick clock ─────────────────────────────── */

static uint32_t s_ticks = 0;

TickType_t xTaskGetTickCount(void) {
    return (TickType_t) s_ticks;
}

void vTaskDelay(TickType_t ticks) {
    s_ticks += (uint32_t) ticks;
}

/* ── no-op mutexes (controllable for A19/F40) ─────────────────── */

bool g_mutex_busy = false;          /* xSemaphoreTake returns pdFALSE */
uint32_t g_mutex_hold_ticks = 0;    /* xSemaphoreTake advances the clock */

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
    if (g_mutex_busy) {
        return pdFALSE;
    }
    if (g_mutex_hold_ticks > 0) {
        s_ticks += g_mutex_hold_ticks;   /* simulate the mutex hold time */
    }
    return pdTRUE;
}

int xSemaphoreGive(SemaphoreHandle_t sem) {
    (void) sem;
    return pdTRUE;
}

void stub_usb_cdc_reset(void) {
    g_write_queue_bytes = 0;
    g_write_queue_calls = 0;
    g_write_flush_calls = 0;
    g_write_clear_calls = 0;
    g_mutex_busy = false;
    g_mutex_hold_ticks = 0;
    s_ticks = 0;
    usb_cdc_tx_mutex = (SemaphoreHandle_t) 1;
}
