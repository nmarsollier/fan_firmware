#pragma once

#include <stdint.h>
#include <stdbool.h>

/*
 * Fan hardware profile — the build-time data that distinguishes one board from
 * another: the GPIO assignment and whether a temperature sensor is fitted.
 *
 * Exactly one provider of `fan_profile` is compiled in (see the top-level
 * CMakeLists.txt); business code reads the struct and never branches on profile
 * names, so the same logic drives a board with or without the DS18B20 (D16/D17).
 * GPIO numbers are plain ints so this header stays free of ESP-IDF driver
 * dependencies.
 */

typedef struct {
    int fan_pwm_gpio;          /* Noctua PWM speed input (25 kHz LEDC)   */
    int relay_gpio;            /* fan 12 V relay enable                  */
    int button_gpio;           /* fan-mode cycle button (push-to-GND)    */
    int led_gpio;              /* onboard RGB status LED (WS2812, RMT)   */
    int ds18b20_gpio;          /* 1-wire DS18B20; -1 when no sensor      */
    bool has_temperature_sensor; /* the board physically has a DS18B20 (D18) */
} FanHardwareProfile;

typedef struct {
    const char *id;             /* stable profile identifier             */
    const char *name;           /* human-readable profile name           */
    uint32_t profile_revision;  /* revision of this profile's data       */
    FanHardwareProfile hardware;
} FanProfile;

extern const FanProfile fan_profile;
