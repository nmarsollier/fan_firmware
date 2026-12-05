/* Proto — proto_capabilities.c — CAPABILITIES: static identity and scale.
 *
 * The handshake already carries the identity (device_type, device_id,
 * firmware_version, boot_id); CAPABILITIES adds the fan-specific static scale —
 * the manual speed range, the running RPM range and the capability flags — all
 * read from config.h so the client derives every expectation without a second
 * source of constants.
 */
#include "proto_internal.h"

#include "config.h"
#include "fan_profile.h"

/* Capability flags, LSB first: rpm, mirror_sensor, reset, bootloader.  The
 * mirror_sensor flag is derived from the hardware profile (D18). */
static int proto_capability_flags(void) {
    int flags = (1 << 0) | (1 << 2) | (1 << 3);  /* rpm, reset, bootloader */
    if (fan_profile.hardware.has_temperature_sensor) {
        flags |= (1 << 1);  /* mirror_sensor */
    }
    return flags;
}

void proto_handle_capabilities(uint32_t id, const proto_csv_field_t *fields, int n) {
    (void) fields;
    if (n != 2) {
        proto_send_result(PROTO_CMD_CAPABILITIES, id, PROTO_RESULT_INVALID_REQUEST);
        return;
    }

    char buf[PROTO_RESPONSE_BUF_SIZE];
    proto_csv_writer_t w;
    proto_csv_writer_init(&w, buf, sizeof(buf));
    proto_csv_writer_append(&w, "%u,%lu,%u", PROTO_CMD_CAPABILITIES,
                            (unsigned long) id, PROTO_RESULT_OK);

    proto_csv_put_text(&w, DEVICE_NAME, PROTO_TEXT_MAX_NAME);
    proto_csv_put_u32(&w, (uint32_t) FAN_SPEED_MIN);
    proto_csv_put_u32(&w, (uint32_t) FAN_SPEED_MAX);
    proto_csv_put_u32(&w, (uint32_t) FAN_RPM_MIN);
    proto_csv_put_u32(&w, (uint32_t) FAN_RPM_MAX);
    proto_csv_put_enum(&w, proto_capability_flags());

    proto_send_writer(&w);
}
