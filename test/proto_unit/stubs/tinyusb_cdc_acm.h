#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum {
    TINYUSB_CDC_ACM_0 = 0,
} tinyusb_cdcacm_itf_t;

/* Minimal cdcacm_event_t: only the fields the firmware callbacks read. */
typedef struct {
    struct {
        bool dtr;
        bool rts;
    } line_state_changed_data;
} cdcacm_event_t;

typedef void (*tinyusb_cdcacm_callback_t)(int itf, cdcacm_event_t *event);

typedef struct {
    tinyusb_cdcacm_itf_t cdc_port;
    tinyusb_cdcacm_callback_t callback_rx;
    tinyusb_cdcacm_callback_t callback_rx_wanted_char;
    tinyusb_cdcacm_callback_t callback_line_state_changed;
    tinyusb_cdcacm_callback_t callback_line_coding_changed;
} tinyusb_config_cdcacm_t;

size_t tinyusb_cdcacm_write_queue(tinyusb_cdcacm_itf_t itf,
                                  const uint8_t *in_buf, size_t in_size);
int tinyusb_cdcacm_write_flush(tinyusb_cdcacm_itf_t itf, uint32_t timeout_ms);
esp_err_t tinyusb_cdcacm_init(const tinyusb_config_cdcacm_t *acm_cfg);
esp_err_t tinyusb_cdcacm_read(tinyusb_cdcacm_itf_t itf,
                              uint8_t *out_buf, size_t out_size, size_t *bytes_read);
