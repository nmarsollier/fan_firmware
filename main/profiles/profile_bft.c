/* Profile — profile_bft.c
 *
 * BFT: FAN without a temperature sensor.  The DS18B20 GPIO is unassigned (-1)
 * and has_temperature_sensor is false, so the sensor module never touches
 * OneWire.
 */
#include "fan_profile.h"

const FanProfile fan_profile = {
    .id = "bft",
    .name = "BFT",
    .profile_revision = 1,
    .hardware = {
        .fan_pwm_gpio = 1,
        .relay_gpio = 8,
        .button_gpio = 3,
        .led_gpio = 48,
        .ds18b20_gpio = -1,
        .has_temperature_sensor = false,
    },
};
