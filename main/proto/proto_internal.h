/* proto_internal.h — internal API shared among the proto module files. */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fan.h"

#include "proto_csv.h"
#include "proto_line.h"

/* Firmware build version reported by the handshake. */
#define FAN_FIRMWARE_VERSION "0.1.0"

/* Fan identity (§5): device_type is the shared fleet enum (1 = accessories);
 * the device_id is what distinguishes this accessory. */
#define FAN_DEVICE_TYPE  1
#define FAN_DEVICE_ID    "fan"

/* Stable command ids (§6).  Per-device: 0–3 and 17 are shared with the mount,
 * 4/5/7 are fan-specific; id 6 is unassigned. */
#define PROTO_CMD_HANDSHAKE     0
#define PROTO_CMD_CAPABILITIES  1
#define PROTO_CMD_STATE         2
#define PROTO_CMD_CONFIG_GET    3
#define PROTO_CMD_MODE          4
#define PROTO_CMD_SPEED         5
#define PROTO_CMD_BOOTLOADER    7
#define PROTO_CMD_RESET         17

/* Response buffer: a full line plus the terminating NUL (LF is appended on
 * send, CR is never emitted). */
#define PROTO_RESPONSE_BUF_SIZE (PROTO_MAX_LINE + 1)

/* Bounded TX drain timeout used while a deferred action (RESET/BOOTLOADER) is
 * pending, so a response is either delivered or abandoned before the 200 ms
 * reboot fires (F41). */
#define PROTO_ACK_SEND_TIMEOUT_MS 100

/* ── Wire-identifier mappings (§7) ─────────────────────────────── */

static inline int proto_mode_wire(FanMode m) {
    switch (m) {
    case FAN_MODE_OFF:    return 0;
    case FAN_MODE_AUTO:   return 1;
    case FAN_MODE_MANUAL: return 2;
    default:              return 0;
    }
}

static inline FanMode proto_mode_from_wire(uint32_t v) {
    switch (v) {
    case 0: return FAN_MODE_OFF;
    case 1: return FAN_MODE_AUTO;
    case 2: return FAN_MODE_MANUAL;
    default: return FAN_MODE_OFF;
    }
}

/* ── Session / identity (proto_session.c) ──────────────────────── */

void proto_session_init(void);
uint32_t proto_boot_id(void);
uint32_t proto_config_rev(void);
void proto_config_rev_bump(void);
bool proto_session_handshake_done(void);
void proto_session_mark_handshake(void);
/* Revoke protocol authorization (a failed/incompatible handshake) without
 * touching the idempotency cache. */
void proto_session_invalidate(void);
/* Full session teardown: revoke authorization and clear the idempotency cache. */
void proto_session_reset(void);

/* ── Idempotency (proto_session.c) ─────────────────────────────── */

typedef enum {
    PROTO_IDEM_MISS = 0,   /* not seen — execute */
    PROTO_IDEM_REPLAY,     /* seen with same cmd+args — replay recorded result */
    PROTO_IDEM_COLLISION,  /* seen with different cmd+args — reject */
} proto_idem_result_t;

proto_idem_result_t proto_action_lookup(uint32_t id, uint32_t cmd,
                                        const double *args, uint8_t nargs,
                                        uint8_t *result_out);
void proto_action_record(uint32_t id, uint32_t cmd,
                         const double *args, uint8_t nargs, uint8_t result);
/* True when `id` is cached under a different command — a collision that must be
 * rejected regardless of which command carries it.  `cmd` is the full u32 field,
 * never truncated, so an unknown (large) command id cannot alias a known one. */
bool proto_id_collides(uint32_t id, uint32_t cmd);

/* ── Pending deferred action (proto_action.c) ────────────────────
 *
 * One flag for "a RESET/BOOTLOADER timer is armed or about to be armed".  Its
 * lifecycle is independent of the idempotency cache and of proto_session_reset:
 * it is cleared only when the timer callback runs (or the device reboots). */
bool proto_action_pending(void);
void proto_action_set_pending(void);
void proto_action_clear_pending(void);

/* The bounded TX drain timeout to use while a deferred action is pending: the
 * nominal PROTO_ACK_SEND_TIMEOUT_MS, capped by the time remaining before the
 * 200 ms reboot fires (F41).  Returns 0 when the reboot is already due. */
uint32_t proto_action_tx_timeout_ms(void);

/* ── Framing (proto_frame.c) ───────────────────────────────────── */

void proto_feed(const uint8_t *data, size_t len);
void proto_frame_reset(void);
void proto_send_line(const char *line);

/* Emit a response carrying only the result code: "<cmd>,<id>,<result>". */
void proto_send_result(uint32_t cmd, uint32_t id, uint8_t result);

/* Same as proto_send_result(), but queues the line with a bounded drain timeout
 * instead of the default.  Used for the deferred-action ACK, which must be
 * queued (or abandoned) before the 200 ms reboot fires. */
void proto_send_result_timeout(uint32_t cmd, uint32_t id, uint8_t result,
                               uint32_t timeout_ms);

/* Finalize a response writer: send its line, or log an over-long refusal. */
void proto_send_writer(proto_csv_writer_t *w);

/* ── Dispatch (proto_dispatch.c) ───────────────────────────────── */

void proto_dispatch_line(const char *line);
/* A line that failed framing: recover cmd/id for correlation, or answer the
 * uncorrelated sentinel.  Never routes to a handler. */
void proto_dispatch_malformed(const char *line);
void proto_handle_handshake(uint32_t id, const proto_csv_field_t *fields, int n);

/* ── Handlers ──────────────────────────────────────────────────── */

void proto_handle_capabilities(uint32_t id, const proto_csv_field_t *fields, int n);
void proto_handle_state(uint32_t id, const proto_csv_field_t *fields, int n);
void proto_handle_config_get(uint32_t id, const proto_csv_field_t *fields, int n);
void proto_handle_mode(uint32_t id, const proto_csv_field_t *fields, int n);
void proto_handle_speed(uint32_t id, const proto_csv_field_t *fields, int n);
void proto_handle_bootloader(uint32_t id, const proto_csv_field_t *fields, int n);
void proto_handle_reset(uint32_t id, const proto_csv_field_t *fields, int n);
