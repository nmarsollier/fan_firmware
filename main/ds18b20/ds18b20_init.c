/* Ds18b20 — ds18b20_init.c
 *
 * Purpose: bring up the mirror-temperature sensor on its 1-wire bus.
 *
 * The sensor is brought up on FAN_DS18B20_GPIO (1-wire).  A missing sensor at
 * boot is not fatal (D15), and ds18b20_update() re-probes a later-connected
 * sensor (D10).  A bus that fails to be created is retried periodically (F09).
 */
#include "ds18b20_internal.h"

#include "config.h"
#include "esp_log.h"

static const char *TAG = "DS18B20_INIT";

Ds18b20Sensor ds18b20_sensor;

esp_err_t ds18b20_bus_create(void) {
    onewire_bus_config_t bus_config = {
        .bus_gpio_num = FAN_DS18B20_GPIO,
        .flags.en_pull_up = true,
    };
    onewire_bus_rmt_config_t rmt_config = {
        .max_rx_bytes = 9,  /* 8 scratchpad bytes + CRC */
    };

    esp_err_t err = onewire_new_bus_rmt(&bus_config, &rmt_config, &ds18b20_sensor.bus);
    if (err != ESP_OK) {
        ds18b20_sensor.bus = NULL;   /* never retain a half-initialised handle */
        ESP_LOGE(TAG, "1-wire bus on GPIO %d failed: %s",
                 FAN_DS18B20_GPIO, esp_err_to_name(err));
    }
    return err;
}

esp_err_t ds18b20_init(void) {
    ds18b20_sensor.bus = NULL;
    ds18b20_sensor.lock = NULL;
    ds18b20_sensor.present = false;
    ds18b20_sensor.valid = false;
    ds18b20_sensor.ever_valid = false;
    ds18b20_sensor.converting = false;
    ds18b20_sensor.convert_started_us = 0;
    ds18b20_sensor.next_read_us = 0;   /* read immediately at boot */
    ds18b20_sensor.temperature_c = 0.0f;
    ds18b20_sensor.consecutive_failures = 0;
    ds18b20_sensor.probe_countdown = 0;

    /* Static mutex: cannot fail, so the sensor state is always synchronised
     * (A33). */
    ds18b20_sensor.lock = xSemaphoreCreateMutexStatic(&ds18b20_sensor.lock_buffer);

    if (ds18b20_bus_create() != ESP_OK) {
        /* F09: arm the periodic retry — ds18b20_update() re-creates the bus. */
        ds18b20_sensor.probe_countdown = DS18B20_PROBE_INTERVAL_TICKS;
        return ESP_ERR_INVALID_STATE;
    }

    /* A reset pulse finds any device on the bus.  Single-threaded here (the
     * runtime loop has not started yet), so the state writes need no lock. */
    if (onewire_bus_reset(ds18b20_sensor.bus) == ESP_OK) {
        ds18b20_sensor.present = true;
        ds18b20_sensor.probe_countdown = 0;
        ESP_LOGI(TAG, "DS18B20 ready on GPIO %d", FAN_DS18B20_GPIO);
        return ESP_OK;
    }

    /* No sensor at boot: a valid configuration (D15).  ds18b20_update()
     * re-probes at a bounded interval. */
    ESP_LOGI(TAG, "no DS18B20 on GPIO %d — optional sensor absent", FAN_DS18B20_GPIO);
    return ESP_ERR_NOT_FOUND;
}
