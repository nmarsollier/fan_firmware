/* Ds18b20 — ds18b20_init.c
 *
 * Purpose: bring up the mirror-temperature sensor on its 1-wire bus.
 *
 * The sensor is only brought up when the board profile declares it
 * (fan_profile.hardware.has_temperature_sensor — D18).  A board without a sensor
 * leaves the bus NULL so no OneWire operation, probe or acquisition ever runs.
 * A missing sensor on a sensor board is not fatal (D15), and ds18b20_update()
 * re-probes a later-connected sensor (D10).
 */
#include "ds18b20_internal.h"

#include "esp_log.h"
#include "fan_profile.h"

static const char *TAG = "DS18B20_INIT";

Ds18b20Sensor ds18b20_sensor;

esp_err_t ds18b20_init(void) {
    ds18b20_sensor.bus = NULL;
    ds18b20_sensor.lock = NULL;
    ds18b20_sensor.present = false;
    ds18b20_sensor.valid = false;
    ds18b20_sensor.ever_valid = false;
    ds18b20_sensor.converting = false;
    ds18b20_sensor.convert_started_us = 0;
    ds18b20_sensor.temperature_c = 0.0f;
    ds18b20_sensor.consecutive_failures = 0;
    ds18b20_sensor.probe_countdown = 0;

    /* Static mutex: cannot fail, so the sensor state is always synchronised
     * (A33).  Created even without a sensor so the snapshot getters stay safe. */
    ds18b20_sensor.lock = xSemaphoreCreateMutexStatic(&ds18b20_sensor.lock_buffer);

    /* D18: a board without a sensor never brings up OneWire — the bus stays NULL
     * and every getter reports a permanently absent sensor. */
    if (!fan_profile.hardware.has_temperature_sensor) {
        return ESP_OK;
    }

    onewire_bus_config_t bus_config = {
        .bus_gpio_num = fan_profile.hardware.ds18b20_gpio,
        .flags.en_pull_up = true,
    };
    onewire_bus_rmt_config_t rmt_config = {
        .max_rx_bytes = 9,  /* 8 scratchpad bytes + CRC */
    };

    esp_err_t err = onewire_new_bus_rmt(&bus_config, &rmt_config, &ds18b20_sensor.bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "1-wire bus on GPIO %d failed: %s",
                 fan_profile.hardware.ds18b20_gpio, esp_err_to_name(err));
        return err;
    }

    /* A reset pulse finds any device on the bus. */
    err = onewire_bus_reset(ds18b20_sensor.bus);
    if (err != ESP_OK) {
        /* No sensor at boot: a valid configuration (D15).  ds18b20_update()
         * re-probes at a bounded interval. */
        ESP_LOGI(TAG, "no DS18B20 on GPIO %d — optional sensor absent",
                 fan_profile.hardware.ds18b20_gpio);
        return err;
    }

    ds18b20_sensor.present = true;
    ds18b20_sensor.probe_countdown = 0;
    ESP_LOGI(TAG, "DS18B20 ready on GPIO %d", fan_profile.hardware.ds18b20_gpio);
    return ESP_OK;
}
