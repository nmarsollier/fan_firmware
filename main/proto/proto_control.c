/* Proto — proto_control.c — MODE and SPEED.
 *
 * Continuous fan setters.  Both are idempotent by nature and are not recorded in
 * the action idempotency ring, matching MOUNT's control writes.  SPEED rejects
 * out-of-range values explicitly (never clamps silently); the gateway re-reads
 * STATE to observe the result.
 */
#include "proto_internal.h"

#include "config.h"

void proto_handle_mode(uint32_t id, const proto_csv_field_t *fields, int n) {
    if (n != 3) {
        proto_send_result(PROTO_CMD_MODE, id, PROTO_RESULT_INVALID_REQUEST);
        return;
    }

    uint32_t mode = 0;
    if (!proto_csv_field_u32(&fields[2], &mode) || mode > 2) {
        proto_send_result(PROTO_CMD_MODE, id, PROTO_RESULT_INVALID_REQUEST);
        return;
    }

    if (!fan_set_mode(proto_mode_from_wire(mode))) {
        proto_send_result(PROTO_CMD_MODE, id, PROTO_RESULT_ERROR_STATE);
        return;
    }
    proto_send_result(PROTO_CMD_MODE, id, PROTO_RESULT_OK);
}

void proto_handle_speed(uint32_t id, const proto_csv_field_t *fields, int n) {
    if (n != 3) {
        proto_send_result(PROTO_CMD_SPEED, id, PROTO_RESULT_INVALID_REQUEST);
        return;
    }

    uint32_t speed = 0;
    if (!proto_csv_field_u32(&fields[2], &speed)) {
        proto_send_result(PROTO_CMD_SPEED, id, PROTO_RESULT_INVALID_REQUEST);
        return;
    }
    if (speed < (uint32_t) FAN_SPEED_MIN || speed > (uint32_t) FAN_SPEED_MAX) {
        proto_send_result(PROTO_CMD_SPEED, id, PROTO_RESULT_OUT_OF_RANGE);
        return;
    }

    if (!fan_set_speed((uint8_t) speed)) {
        proto_send_result(PROTO_CMD_SPEED, id, PROTO_RESULT_ERROR_STATE);
        return;
    }
    proto_send_result(PROTO_CMD_SPEED, id, PROTO_RESULT_OK);
}
