/*
 * Profile unit test — validates the compiled hardware profile: non-empty
 * identity, valid and non-conflicting GPIOs, and the has_temperature_sensor /
 * ds18b20_gpio consistency.  Pure data, no hardware.  Runs for whichever profile
 * the host Makefile selects (PROFILE=bft|stella).
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "fan_profile.h"

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        g_failures++; \
        printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

/* ESP32-S3 has GPIO0-21 and GPIO26-48 (22-25 are not exposed). */
static bool gpio_valid(int gpio) {
    return (gpio >= 0 && gpio <= 21) || (gpio >= 26 && gpio <= 48);
}

/* Reserved ESP32-S3 pins: the native USB (19/20), the SPI flash (26-32), and the
 * input-only VDD_SPI strapping pins (45/46) that cannot drive an output.  Every
 * remaining valid pin is bidirectional (input + output), so the button (input)
 * and the PWM/relay/LED/1-wire outputs are all satisfiable. */
static bool gpio_reserved(int gpio) {
    return gpio == 19 || gpio == 20 || (gpio >= 26 && gpio <= 32) || gpio == 45 || gpio == 46;
}

static bool gpio_usable(int gpio) {
    return gpio_valid(gpio) && !gpio_reserved(gpio);
}

int main(void) {
    const FanProfile *p = &fan_profile;

    printf("profile: %s (%s)\n", p->id, p->name);

    /* Identity. */
    CHECK(p->id != NULL && p->id[0] != '\0');
    CHECK(p->name != NULL && p->name[0] != '\0');
    CHECK(p->profile_revision >= 1);

    /* Common GPIOs are always assigned, valid and not reserved. */
    CHECK(gpio_usable(p->hardware.fan_pwm_gpio));
    CHECK(gpio_usable(p->hardware.relay_gpio));
    CHECK(gpio_usable(p->hardware.button_gpio));
    CHECK(gpio_usable(p->hardware.led_gpio));

    /* D18: has_temperature_sensor ↔ ds18b20_gpio consistency. */
    if (p->hardware.has_temperature_sensor) {
        CHECK(gpio_usable(p->hardware.ds18b20_gpio));
    } else {
        CHECK(p->hardware.ds18b20_gpio == -1);
    }

    /* No GPIO conflict: every assigned GPIO is pairwise distinct. */
    int gpios[5] = {
        p->hardware.fan_pwm_gpio,
        p->hardware.relay_gpio,
        p->hardware.button_gpio,
        p->hardware.led_gpio,
        p->hardware.ds18b20_gpio,
    };
    for (int i = 0; i < 5; i++) {
        for (int j = i + 1; j < 5; j++) {
            CHECK(gpios[i] != gpios[j]);
        }
    }

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
