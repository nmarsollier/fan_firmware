#pragma once

#include <stdbool.h>

#include "esp_err.h"

/*
 * DS18B20 mirror-temperature sensor on the dedicated 1-wire FAN_DS18B20_GPIO.
 *
 * The sensor is **optional** (D15): the fan works identically without one.  It
 * is read with a non-blocking state machine: the ~750 ms conversion is awaited
 * across ticks, while the 1-wire transactions themselves are synchronous with
 * bounded timeouts.  A sensor that is absent at boot is re-probed at a bounded
 * interval (D10); a sensor that stops reading is re-acquired automatically.  The
 * latest reading and the detection state are cached and exposed below, and are
 * serialised so a snapshot is coherent (A09).
 */

/* Coherent snapshot of the sensor state. */
typedef struct {
    bool present;            /* currently detected (responds to a reset) */
    bool valid;              /* a valid (CRC-checked) reading is cached */
    float temperature_c;     /* cached temperature (valid only when valid) */
    bool persistent_failure; /* a previously-valid sensor stopped reading (D11) */
} Ds18b20State;

/*
 * Bring up the 1-wire bus and probe for the sensor.  Returns ESP_OK when the
 * sensor answered the boot reset, or an error otherwise.  A missing sensor is
 * not fatal: the environment module reports the mirror unavailable.
 */
esp_err_t ds18b20_init(void);

/*
 * Advance the conversion/read state machine (the conversion wait is non-blocking;
 * the 1-wire transactions are synchronous with bounded timeouts).  Called
 * periodically from the peripheral task.
 */
void ds18b20_update(void);

/* True once a sensor is currently detected (at boot or later, D10). */
bool ds18b20_is_present(void);

/* True once a temperature has been read successfully. */
bool ds18b20_reading_valid(void);

/* Last cached mirror temperature in °C (valid only when reading_valid()). */
float ds18b20_get_temperature_c(void);

/* True when a previously-valid sensor has stopped producing valid readings for
 * a persistent interval (D11).  False if a sensor was never detected. */
bool ds18b20_persistent_failure(void);

/* Coherent snapshot of the sensor state. */
void ds18b20_get_state(Ds18b20State *out);
