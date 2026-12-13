/* Ds18b20 — ds18b20_parse.c — pure scratchpad temperature parsing. */
#include "ds18b20_parse.h"

#include <stddef.h>

/* Physical measurement range of the DS18B20 (datasheet), in 1/16 °C raw units:
 * -55.0 °C .. +125.0 °C.  A scratchpad outside this range is not a real
 * conversion (a broken read, or a sensor that never converted), so it is
 * rejected rather than published. */
#define DS18B20_TEMP_RAW_MIN  (-880)
#define DS18B20_TEMP_RAW_MAX  (2000)

esp_err_t ds18b20_parse_temperature(const uint8_t sp[9], float *out) {
    if (out == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    /* Mask the unused low bits for the sensor's resolution.  The resolution is
     * the two config bits (sp[4] bits 6..5); masking with 0x03 keeps the reserved
     * bit 7 from indexing lsb_mask out of bounds (A05/A06). */
    const uint8_t lsb_mask[4] = { 0x07, 0x03, 0x01, 0x00 };
    uint8_t resolution = (sp[4] >> 5) & 0x03;
    uint8_t lsb = sp[0] & ~lsb_mask[resolution];
    int16_t raw = (int16_t)((sp[1] << 8) | lsb);

    /* F11: reject readings outside the physical range, inclusive of both ends.
     * The power-on default (85.0 °C) is inside the range and is a legitimate
     * temperature, so it is not special-cased here: the convert-before-read
     * ordering in ds18b20_read.c is what keeps the power-on value from being
     * published as a fresh reading. */
    if (raw < DS18B20_TEMP_RAW_MIN || raw > DS18B20_TEMP_RAW_MAX) {
        return ESP_ERR_INVALID_STATE;
    }

    *out = raw / 16.0f;
    return ESP_OK;
}
