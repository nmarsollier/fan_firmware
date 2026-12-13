/* Led — led_update.c
 *
 * Purpose: periodic LED state decision — the single public entry point for all
 * LED state changes.
 *
 * Called from the peripheral task every ~200 ms.  Picks the LED state:
 *
 *   1. Manual mode          -> blue (solid) — mode indication is preserved.
 *   2. Persistent sensor failure (a previously-valid sensor stopped reading)
 *                            -> green beacon (blink-blink-pause).
 *   3. Off mode             -> red (solid).
 *   4. Auto mode            -> green (solid).
 *
 * An absent sensor is a valid configuration (D15): it is never a fault by
 * itself, and the initial conversion is not a fault.  Only a sensor that was
 * previously operative and then stopped reading is flagged (D11).
 *
 * No other module calls led_set_state() directly.  This keeps all LED logic
 * cohesive in one place.
 */
#include "led_internal.h"

#include "ds18b20.h"
#include "fan.h"

void led_update(void) {
    /* A30: MANUAL (blue) has priority over the persistent-sensor-failure
     * beacon — the mode indication is always preserved.  The beacon is only
     * shown in off/auto modes. */
    if (fan_get_mode() == FAN_MODE_MANUAL) {
        led_set_state(LED_STATE_MANUAL);
    } else if (ds18b20_persistent_failure()) {
        led_set_state(LED_STATE_ERROR);
        led_beacon_update();   /* advance the animation (driven by the runtime) */
    } else if (fan_get_mode() == FAN_MODE_OFF) {
        led_set_state(LED_STATE_OFF);
    } else {
        led_set_state(LED_STATE_AUTO);
    }
}
