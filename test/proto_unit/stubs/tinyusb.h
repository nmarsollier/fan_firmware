#pragma once

#include "esp_err.h"

typedef struct {
    struct {
        int xCoreID;
        int priority;
    } task;
} tinyusb_config_t;

esp_err_t tinyusb_driver_install(const tinyusb_config_t *config);
esp_err_t tinyusb_driver_uninstall(void);
