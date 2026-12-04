/* Ds18b20 — ds18b20_parse.c — pure scratchpad temperature parsing. */
#include "ds18b20_parse.h"

#include <stddef.h>

esp_err_t ds18b20_parse_temperature(const uint8_t sp[9], float *out) {
    if (out == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    /* Reject the power-on default (85.0 °C) of an unread sensor. */
    if (sp[0] == 0x50 && sp[1] == 0x05) {
        return ESP_ERR_INVALID_STATE;
    }

    /* Mask the unused low bits for the sensor's resolution.  The resolution is
     * the two config bits (sp[4] bits 6..5); masking with 0x03 keeps the reserved
     * bit 7 from indexing lsb_mask out of bounds (A05/A06). */
    const uint8_t lsb_mask[4] = { 0x07, 0x03, 0x01, 0x00 };
    uint8_t resolution = (sp[4] >> 5) & 0x03;
    uint8_t lsb = sp[0] & ~lsb_mask[resolution];
    int16_t raw = (int16_t)((sp[1] << 8) | lsb);
    *out = raw / 16.0f;

    return ESP_OK;
}
