/* Proto — proto_state.c — STATE: a coherent snapshot of the fan.
 *
 * The fan and sensor snapshots are each read under their own lock, so the
 * report is internally consistent (A03/A09).  The mirror temperature is
 * reported with a validity flag; when no reading is available the value is the
 * placeholder 0.00, never a fabricated valid zero.
 */
#include "proto_internal.h"

#include <string.h>

#include "esp_system.h"
#include "esp_timer.h"

#include "ds18b20.h"

/* Wire mapping for the boot reset reason (§7.3). */
static int proto_reset_reason_wire(void) {
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return 0;
    case ESP_RST_SW:       return 1;
    case ESP_RST_PANIC:    return 2;
    case ESP_RST_BROWNOUT: return 3;
    case ESP_RST_WDT:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT: return 4;
    case ESP_RST_USB:      return 5;
    default:               return 6;
    }
}

void proto_handle_state(uint32_t id, const proto_csv_field_t *fields, int n) {
    (void) fields;
    if (n != 2) {
        proto_send_result(PROTO_CMD_STATE, id, PROTO_RESULT_INVALID_REQUEST);
        return;
    }

    FanState fan;
    fan_get_state(&fan);

    /* A26/A26.2: never confirm a hardware state whose apply failed.  The pending
     * failure is read from the same protected snapshot as the state (one mutex
     * acquisition), so it cannot race a concurrent update.  The success arity is
     * unchanged; the failure is the ordinary 3-field ERROR_STATE. */
    if (fan.apply_failed) {
        proto_send_result(PROTO_CMD_STATE, id, PROTO_RESULT_ERROR_STATE);
        return;
    }

    Ds18b20State sensor;
    ds18b20_get_state(&sensor);

    char buf[PROTO_RESPONSE_BUF_SIZE];
    proto_csv_writer_t w;
    proto_csv_writer_init(&w, buf, sizeof(buf));
    proto_csv_writer_append(&w, "%u,%lu,%u", PROTO_CMD_STATE,
                            (unsigned long) id, PROTO_RESULT_OK);

    proto_csv_put_u32(&w, proto_boot_id());
    proto_csv_put_enum(&w, proto_mode_wire(fan.mode));
    proto_csv_put_bool(&w, fan.power);
    proto_csv_put_u32(&w, (uint32_t) fan.speed);
    proto_csv_put_u32(&w, (uint32_t) fan.manual_speed);
    proto_csv_put_u32(&w, (uint32_t) fan.rpm);
    proto_csv_put_bool(&w, sensor.valid);
    proto_csv_put_f32(&w, sensor.valid ? sensor.temperature_c : 0.0f, 2);
    proto_csv_put_bool(&w, sensor.present);
    proto_csv_put_enum(&w, proto_reset_reason_wire());
    proto_csv_put_u32(&w, proto_config_rev());
    proto_csv_put_u64(&w, (uint64_t) (esp_timer_get_time() / 1000));

    proto_send_writer(&w);
}
