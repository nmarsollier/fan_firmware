#pragma once

#include "tinyusb.h"

#define TINYUSB_DEFAULT_CONFIG() ((tinyusb_config_t){ \
    .task = { .xCoreID = 0, .priority = 20 }, \
})
