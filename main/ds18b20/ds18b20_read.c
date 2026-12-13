/* Ds18b20 — ds18b20_read.c
 *
 * Purpose: read the mirror temperature in a non-blocking state machine.
 *
 * The DS18B20 converts in ~750 ms.  ds18b20_update() starts a conversion on one
 * tick and reads the scratchpad on a later tick once the conversion has finished,
 * so the conversion wait never blocks.  The 1-wire transactions themselves
 * (reset, write, read) are synchronous with bounded timeouts.  The temperature is
 * validated with the scratchpad CRC-8 and cached.  The sensor is optional: an
 * absent sensor is re-probed at a bounded interval (D10), and a sensor that stops
 * reading is tracked as a persistent failure (D11) and eventually re-acquired.
 */
#include "ds18b20_internal.h"
#include "ds18b20_parse.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "onewire_cmd.h"
#include "onewire_crc.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "DS18B20_READ";

static void ds18b20_lock(void) {
    xSemaphoreTake(ds18b20_sensor.lock, portMAX_DELAY);
}

static void ds18b20_unlock(void) {
    xSemaphoreGive(ds18b20_sensor.lock);
}

bool ds18b20_is_present(void) {
    bool present;
    ds18b20_lock();
    present = ds18b20_sensor.present;
    ds18b20_unlock();
    return present;
}

bool ds18b20_reading_valid(void) {
    bool valid;
    ds18b20_lock();
    valid = ds18b20_sensor.valid;
    ds18b20_unlock();
    return valid;
}

float ds18b20_get_temperature_c(void) {
    float t;
    ds18b20_lock();
    t = ds18b20_sensor.temperature_c;
    ds18b20_unlock();
    return t;
}

bool ds18b20_persistent_failure(void) {
    bool failure;
    ds18b20_lock();
    failure = ds18b20_sensor.ever_valid
              && ds18b20_sensor.consecutive_failures >= DS18B20_PERSISTENT_FAILURE_READS;
    ds18b20_unlock();
    return failure;
}

void ds18b20_get_state(Ds18b20State *out) {
    if (out == NULL) {
        return;
    }
    ds18b20_lock();
    out->present = ds18b20_sensor.present;
    out->valid = ds18b20_sensor.valid;
    out->temperature_c = ds18b20_sensor.temperature_c;
    out->persistent_failure = ds18b20_sensor.ever_valid
        && ds18b20_sensor.consecutive_failures >= DS18B20_PERSISTENT_FAILURE_READS;
    ds18b20_unlock();
}

/* Start a conversion (reset + skip-rom + convert).  The reset and write are
 * synchronous 1-wire transactions with bounded timeouts; the conversion itself
 * completes asynchronously and is awaited on a later tick. */
static esp_err_t start_conversion(void) {
    esp_err_t err = onewire_bus_reset(ds18b20_sensor.bus);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t cmd[2] = { ONEWIRE_CMD_SKIP_ROM, DS18B20_CMD_CONVERT_TEMP };
    return onewire_bus_write_bytes(ds18b20_sensor.bus, cmd, sizeof(cmd));
}

/* Read and validate the 9-byte scratchpad, then convert to °C. */
static esp_err_t read_scratchpad(float *temperature_c) {
    esp_err_t err = onewire_bus_reset(ds18b20_sensor.bus);
    if (err != ESP_OK) {
        return err;
    }

    uint8_t cmd[2] = { ONEWIRE_CMD_SKIP_ROM, DS18B20_CMD_READ_SCRATCHPAD };
    err = onewire_bus_write_bytes(ds18b20_sensor.bus, cmd, sizeof(cmd));
    if (err != ESP_OK) {
        return err;
    }

    uint8_t sp[9] = { 0 };
    err = onewire_bus_read_bytes(ds18b20_sensor.bus, sp, sizeof(sp));
    if (err != ESP_OK) {
        return err;
    }

    /* Scratchpad CRC covers the first 8 bytes. */
    if (onewire_crc8(0, sp, 8) != sp[8]) {
        return ESP_ERR_INVALID_CRC;
    }

    err = ds18b20_parse_temperature(sp, temperature_c);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "scratchpad value rejected (%s)", esp_err_to_name(err));
    }
    return err;
}

/* Record a failed read cycle and, after a persistent run, mark the sensor
 * absent so the probe loop re-acquires it (D10).  Caller holds the lock. */
static void note_failure(void) {
    ds18b20_sensor.valid = false;
    ds18b20_sensor.consecutive_failures++;
    if (ds18b20_sensor.consecutive_failures >= DS18B20_PERSISTENT_FAILURE_READS) {
        ds18b20_sensor.present = false;
        ds18b20_sensor.converting = false;
        ds18b20_sensor.probe_countdown = 0;
    }
}

void ds18b20_update(void) {
    /* F09: if the bus could not be created, retry at a bounded interval.  A
     * permanent failure stays cheap (one quick alloc attempt every ~1 s) and
     * never disturbs the fan. */
    if (ds18b20_sensor.bus == NULL) {
        if (ds18b20_sensor.probe_countdown > 0) {
            ds18b20_sensor.probe_countdown--;
            return;
        }
        ds18b20_sensor.probe_countdown = DS18B20_PROBE_INTERVAL_TICKS;
        if (ds18b20_bus_create() != ESP_OK) {
            return;
        }
        /* Bus created; probe for a sensor immediately (fall through). */
        ds18b20_sensor.probe_countdown = 0;
    }

    /* A currently-absent sensor is re-probed at a bounded interval (D10). */
    if (!ds18b20_sensor.present) {
        if (ds18b20_sensor.probe_countdown > 0) {
            ds18b20_sensor.probe_countdown--;
            return;
        }
        ds18b20_sensor.probe_countdown = DS18B20_PROBE_INTERVAL_TICKS;
        if (onewire_bus_reset(ds18b20_sensor.bus) == ESP_OK) {
            /* A23: protect the state writes with the same lock as the snapshot;
             * A22: do NOT clear consecutive_failures here — the persistent
             * diagnostic stays until a valid reading recovers. */
            ds18b20_lock();
            ds18b20_sensor.present = true;
            ds18b20_sensor.converting = false;
            ds18b20_unlock();
            ESP_LOGI(TAG, "DS18B20 detected");
        }
        return;
    }

    if (!ds18b20_sensor.converting) {
        /* Throttle the normal read cadence to DS18B20_READ_INTERVAL_US; a failed
         * read resets next_read_us to "now" so recovery stays immediate. */
        if (esp_timer_get_time() < ds18b20_sensor.next_read_us) {
            return;
        }
        if (start_conversion() != ESP_OK) {
            /* Sensor went away mid-run; count the failure and re-acquire. */
            ds18b20_lock();
            note_failure();
            ds18b20_sensor.next_read_us = esp_timer_get_time();
            ds18b20_unlock();
            return;
        }
        ds18b20_sensor.converting = true;
        ds18b20_sensor.convert_started_us = esp_timer_get_time();
        return;
    }

    /* Wait for the conversion to finish before reading. */
    if (esp_timer_get_time() - ds18b20_sensor.convert_started_us < DS18B20_CONVERT_TIME_US) {
        return;
    }

    float t;
    bool ok = (read_scratchpad(&t) == ESP_OK);

    ds18b20_lock();
    if (ok) {
        ds18b20_sensor.temperature_c = t;
        ds18b20_sensor.valid = true;
        ds18b20_sensor.ever_valid = true;
        ds18b20_sensor.consecutive_failures = 0;
        ds18b20_sensor.next_read_us = esp_timer_get_time() + DS18B20_READ_INTERVAL_US;
    } else {
        note_failure();
        ds18b20_sensor.next_read_us = esp_timer_get_time();
    }
    ds18b20_sensor.converting = false;
    ds18b20_unlock();
}
