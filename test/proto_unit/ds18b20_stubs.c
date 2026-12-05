/*
 * Host stubs for the DS18B20 state-machine test: a controllable 1-wire bus
 * (reset/write/read with a scripted scratchpad), a real Dallas CRC8, a simulated
 * clock, and no-op FreeRTOS primitives.  No hardware.
 */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#include "onewire_bus.h"
#include "onewire_crc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

/* ── controllable 1-wire bus ────────────────────────────────────── */

bool g_onewire_new_fail = false;
int g_onewire_reset_result = 0;     /* 0 = device present (ESP_OK) */
int g_onewire_write_result = 0;     /* 0 = OK */
int g_onewire_read_result = 0;      /* 0 = OK */
uint8_t g_scratchpad[9] = { 0 };    /* returned by read_bytes */

int g_onewire_new_calls = 0;
int g_onewire_reset_calls = 0;
int g_onewire_write_calls = 0;
int g_onewire_read_calls = 0;

esp_err_t onewire_new_bus_rmt(const onewire_bus_config_t *bus_config,
                              const onewire_bus_rmt_config_t *rmt_config,
                              onewire_bus_handle_t *ret_bus) {
    (void) bus_config;
    (void) rmt_config;
    g_onewire_new_calls++;
    if (g_onewire_new_fail) {
        return -1;
    }
    if (ret_bus != NULL) {
        *ret_bus = (onewire_bus_handle_t) 1;
    }
    return 0;
}

esp_err_t onewire_bus_reset(onewire_bus_handle_t bus) {
    (void) bus;
    g_onewire_reset_calls++;
    return g_onewire_reset_result;
}

esp_err_t onewire_bus_write_bytes(onewire_bus_handle_t bus, const uint8_t *tx_data, uint8_t tx_data_size) {
    (void) bus;
    (void) tx_data;
    (void) tx_data_size;
    g_onewire_write_calls++;
    return g_onewire_write_result;
}

esp_err_t onewire_bus_read_bytes(onewire_bus_handle_t bus, uint8_t *rx_buf, size_t rx_buf_size) {
    (void) bus;
    g_onewire_read_calls++;
    if (g_onewire_read_result != 0) {
        return g_onewire_read_result;
    }
    for (size_t i = 0; i < rx_buf_size && i < sizeof(g_scratchpad); i++) {
        rx_buf[i] = g_scratchpad[i];
    }
    return 0;
}

/* Dallas CRC8 (the dependency's own algorithm, not fan production logic). */
uint8_t onewire_crc8(uint8_t crc, uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

/* ── esp_timer stub (simulated clock) ───────────────────────────── */

static int64_t s_clock_us = 0;

int64_t esp_timer_get_time(void) {
    return s_clock_us;
}

void stub_ds18b20_set_time(int64_t us) {
    s_clock_us = us;
}

/* ── FreeRTOS stubs (single-threaded) ───────────────────────────── */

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
