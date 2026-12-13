/* Main - main.c
 *
 * Purpose: initialize the runtime subsystems, wire the serial protocol, then
 * start the runtime tasks.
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
     * (and before enabling PROTO01).  setup_runtime_start() reboots on an
     * unrecoverable creation failure (F19), so it never returns with the
     * periodic cycle not running. */
    setup_runtime_start();

#if CONFIG_TINYUSB_CDC_ENABLED
    if (usb_ready) {
        proto_init();
    }
#endif

    ESP_LOGI(TAG, "Started");
}
