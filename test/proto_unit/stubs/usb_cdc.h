#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

typedef void (*usb_cdc_rx_fn)(const uint8_t *data, size_t len, void *arg);
typedef void (*usb_cdc_conn_fn)(bool connected, void *arg);

esp_err_t usb_cdc_init(void);
esp_err_t usb_cdc_prepare_download(void);
void usb_cdc_set_rx_callback(usb_cdc_rx_fn cb, void *arg);
void usb_cdc_set_conn_callback(usb_cdc_conn_fn cb, void *arg);

bool usb_cdc_send(const uint8_t *data, size_t len);
bool usb_cdc_send_timeout(const uint8_t *data, size_t len, uint32_t timeout_ms);
bool usb_cdc_conn_pending(void);
