/* Main - main.c
 *
 * Purpose: initialize the runtime subsystems, wire the serial protocol, then
 * start the main loop.
 */
#include "esp_log.h"
#include "runtime.h"

#if CONFIG_TINYUSB_CDC_ENABLED
#include "proto.h"
#endif

static const char *TAG = "MAIN";

void app_main(void) {
    bool usb_ready = setup_init();

    /* A27: start the essential runtime before declaring the device operational
     * (and before enabling PROTO01), so the device never answers as operational
     * while its periodic cycle is not actually running. */
    if (!setup_runtime_start()) {
        ESP_LOGE(TAG, "runtime failed to start; device not operational");
        return;
    }

#if CONFIG_TINYUSB_CDC_ENABLED
    if (usb_ready) {
        proto_init();
    }
#endif

    ESP_LOGI(TAG, "Started");
}
