#pragma once

#include "esp_err.h"

/* Host stubs for the NVS flash initialisation API (runtime_setup.c). */
#define ESP_ERR_NVS_NO_FREE_PAGES      (-5)
#define ESP_ERR_NVS_NEW_VERSION_FOUND  (-6)

esp_err_t nvs_flash_init(void);
esp_err_t nvs_flash_erase(void);
esp_err_t nvs_flash_deinit(void);
