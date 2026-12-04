/* Proto — proto_config.c — CONFIG_GET.
 *
 * The fan has no persistent configuration yet (config/set is not implemented),
 * so CONFIG_GET reports only the persisted config revision — the change-detection
 * mechanism the client can already rely on.
 */
#include "proto_internal.h"

void proto_handle_config_get(uint32_t id, const proto_csv_field_t *fields, int n) {
    (void) fields;
    if (n != 2) {
        proto_send_result(PROTO_CMD_CONFIG_GET, id, PROTO_RESULT_INVALID_REQUEST);
        return;
    }

    char buf[PROTO_RESPONSE_BUF_SIZE];
    proto_csv_writer_t w;
    proto_csv_writer_init(&w, buf, sizeof(buf));
    proto_csv_writer_append(&w, "%u,%lu,%u", PROTO_CMD_CONFIG_GET,
                            (unsigned long) id, PROTO_RESULT_OK);
    proto_csv_put_u32(&w, proto_config_rev());
    proto_send_writer(&w);
}
