/* Runtime - runtime_setup.c
 *
 * Purpose: initialize the subsystems needed before the runtime loop starts.
 *
 * The fan controller is autonomous (D13): the fan and the button are essential
 * and come up first (aborting on failure).  NVS, the status LED, the DS18B20
 * sensor (D15) and the USB transport are non-fatal — a failure in any of them is
 * logged and the standalone fan keeps working.  setup_init() reports whether USB
 * is ready so the caller only starts the protocol when its transport exists.
 */
#include "runtime.h"

#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "buttons.h"
#include "ds18b20.h"
#include "fan.h"
#include "led.h"
#include "usb_cdc.h"

static const char *TAG = "RUNTIME_SETUP";

bool setup_init(void) {
    /* Essential: PWM/relay and the local button (D13). */
    fan_init();
    buttons_init();

    /* Secondary: NVS (persists config_rev).  Non-fatal. */
    esp_err_t nvs_result = nvs_flash_init();
    if (nvs_result == ESP_ERR_NVS_NO_FREE_PAGES || nvs_result == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_result = nvs_flash_erase();
        if (nvs_result == ESP_OK) {
            nvs_result = nvs_flash_init();
        }
    }
    if (nvs_result != ESP_OK) {
        ESP_LOGW(TAG, "NVS init failed (%s); config_rev unpersisted",
                 esp_err_to_name(nvs_result));
    }

    /* Secondary: status LED (led_init() no-ops on failure).  Before the sensor so
     * the 1-wire RMT channel inherits the LED's RMT interrupt priority. */
    led_init();

    /* Optional: mirror sensor (D15). */
    esp_err_t sensor_result = ds18b20_init();
    if (sensor_result != ESP_OK) {
        ESP_LOGW(TAG, "DS18B20 unavailable (%s) — optional sensor absent",
                 esp_err_to_name(sensor_result));
    }

    /* Optional: USB transport.  A failure must not stop autonomous operation. */
    esp_err_t cdc_result = usb_cdc_init();
    if (cdc_result != ESP_OK) {
        ESP_LOGW(TAG, "USB CDC init failed (%s) — standalone operation continues",
                 esp_err_to_name(cdc_result));
    }

    ESP_LOGI(TAG, "Board ready");
    return cdc_result == ESP_OK;
}
