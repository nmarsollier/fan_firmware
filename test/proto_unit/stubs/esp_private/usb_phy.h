#pragma once

#include "esp_err.h"

typedef enum {
    USB_PHY_CTRL_SERIAL_JTAG = 0,
} usb_phy_controller_t;

typedef enum {
    USB_PHY_TARGET_INT = 0,
} usb_phy_target_t;

typedef struct {
    usb_phy_controller_t controller;
    usb_phy_target_t target;
} usb_phy_config_t;

typedef void *usb_phy_handle_t;

esp_err_t usb_new_phy(const usb_phy_config_t *config, usb_phy_handle_t *handle);
