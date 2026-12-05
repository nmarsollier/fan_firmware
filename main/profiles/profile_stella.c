/* Profile — profile_stella.c
 *
 * Stella: FAN with the optional DS18B20 mirror-temperature sensor on the
 * verified GPIO 7.  The sensor is still optional at runtime (it may be absent),
 * but the board physically has the capability (D18).
 */
#include "fan_profile.h"

const FanProfile fan_profile = {
    .id = "stella",
    .name = "Stella",
    .profile_revision = 1,
    .hardware = {
        .fan_pwm_gpio = 1,
        .relay_gpio = 8,
        .button_gpio = 3,
        .led_gpio = 48,
        .ds18b20_gpio = 7,
        .has_temperature_sensor = true,
    },
};
