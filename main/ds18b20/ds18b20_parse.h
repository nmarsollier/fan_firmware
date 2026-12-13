#pragma once

#include <stdint.h>

#include "esp_err.h"

/*
 * Pure DS18B20 temperature parsing (no 1-wire, no hardware).
 *
 * Parses the scratchpad temperature fields (sp[0..1] = raw, sp[4] = config) into
 * degrees Celsius.  The resolution is read from the two config bits (sp[4] bits
 * 6..5), masked with 0x03 so the reserved bit 7 can never index the low-bit mask
 * out of bounds (A05/A06).  Returns ESP_OK, or ESP_ERR_INVALID_STATE for a raw
 * value outside the physical range (-55 °C .. +125 °C).
 */
esp_err_t ds18b20_parse_temperature(const uint8_t sp[9], float *out);
