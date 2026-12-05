/*
 * FAN PROTO01 dispatch unit tests — handshake, dispatch, idempotency, pending
 * deferred action, malformed correlation, timeout recovery and the complete
 * literal wire-contract for all 8 commands, over the real proto
 * framing/dispatch/session/handlers with the fan/ds18b20 and ESP layers stubbed
 * (see stubs.c).  No hardware.
 */
#include <stdio.h>
#include <string.h>

#include "esp_system.h"
#include "fan_profile.h"
#include "proto_internal.h"

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        g_failures++; \
        printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

extern int g_fan_set_mode_calls, g_fan_set_speed_calls;
extern int g_reset_calls, g_timer_create_calls, g_timer_start_calls, g_timer_delete_calls;
extern int g_download_calls;
extern bool g_timer_create_fail, g_timer_start_fail, g_usb_send_fail, g_download_fail;
extern bool g_mirror_present, g_mirror_valid;
extern bool g_fan_apply_failed;
extern bool g_pending_during_prep;
extern float g_mirror_c;
extern bool g_conn_pending;
extern const char *stub_response(void);
extern const char *stub_response_at(int i);
extern int stub_response_count(void);
extern void stub_response_clear(void);
extern void stub_set_time(int64_t us);
extern void stub_nvs_reset(void);
extern void stub_set_reset_reason(esp_reset_reason_t r);
extern void stub_fire_deferred(void);
extern void stub_fan_reset(void);

/* Feed a full LF-terminated line through the framing + dispatch and return the
 * captured (latest) response. */
static const char *send(const char *line) {
    stub_response_clear();
    proto_feed((const uint8_t *) line, strlen(line));
    return stub_response();
}

static void reset_session(void) {
    stub_nvs_reset();       /* config_rev storage back to 0 */
    proto_session_init();   /* re-read config_rev, reset handshake flag */
    proto_session_reset();  /* clear the idempotency ring */
    proto_frame_reset();
    proto_action_clear_pending();  /* simulate a fresh boot */
    stub_fan_reset();              /* fan back to AUTO / manual 100 */

    g_fan_set_mode_calls = g_fan_set_speed_calls = 0;
    g_reset_calls = g_timer_create_calls = g_timer_start_calls = 0;
    g_timer_delete_calls = g_download_calls = 0;
    g_timer_create_fail = g_timer_start_fail = false;
    g_usb_send_fail = false;
    g_download_fail = false;
    g_pending_during_prep = false;
    g_conn_pending = false;
    g_mirror_present = g_mirror_valid = true;
    g_mirror_c = 22.5f;
    g_fan_apply_failed = false;
    stub_set_reset_reason(ESP_RST_POWERON);
    stub_response_clear();
    stub_set_time(0);
}

/* ── handshake ─────────────────────────────────────────────────── */

static void test_handshake_compatible(void) {
    reset_session();
    CHECK(strcmp(send("0,1,2\n"), "0,1,0,2,1,fan,0.1.0,3735928559\n") == 0);
    CHECK(proto_session_handshake_done());
}

static void test_handshake_incompatible(void) {
    reset_session();
    CHECK(strcmp(send("0,1,1\n"), "0,1,3,2\n") == 0);
    CHECK(!proto_session_handshake_done());
}

static void test_handshake_malformed(void) {
    reset_session();
    CHECK(strcmp(send("0,1\n"), "0,1,1\n") == 0);
    CHECK(!proto_session_handshake_done());
}

static void test_handshake_gate(void) {
    reset_session();
    CHECK(strcmp(send("2,1\n"), "2,1,2\n") == 0); /* HANDSHAKE_REQUIRED */
}

static void test_handshake_revoke(void) {
    reset_session();
    send("0,1,2\n");
    CHECK(proto_session_handshake_done());
    send("0,2,1\n");                       /* incompatible → revoke */
    CHECK(!proto_session_handshake_done());
    CHECK(strcmp(send("2,3\n"), "2,3,2\n") == 0);
}

static void test_handshake_collision(void) {
    reset_session();
    send("0,1,2\n");
    send("17,5\n");                        /* RESET id=5 → recorded */
    CHECK(g_timer_create_calls == 1);
    /* HANDSHAKE reusing id=5 collides → rejected and revokes. */
    CHECK(strcmp(send("0,5,2\n"), "0,5,1\n") == 0);
    CHECK(!proto_session_handshake_done());
}

/* ── idempotency ───────────────────────────────────────────────── */

static void test_idempotency_replay(void) {
    reset_session();
    send("0,1,2\n");
    CHECK(strcmp(send("17,5\n"), "17,5,0\n") == 0);
    CHECK(g_timer_create_calls == 1);
    CHECK(strcmp(send("17,5\n"), "17,5,0\n") == 0); /* replay */
    CHECK(g_timer_create_calls == 1);                /* not re-executed */
}

static void test_idempotency_collision(void) {
    reset_session();
    send("0,1,2\n");
    send("17,6\n");
    CHECK(g_timer_create_calls == 1);
    /* Same id reused under a different command → collision. */
    CHECK(strcmp(send("7,6\n"), "7,6,1\n") == 0);
    CHECK(g_timer_create_calls == 1);
}

static void test_dispatch_collision_outside_cache(void) {
    reset_session();
    send("0,1,2\n");
    send("17,7\n");
    CHECK(g_timer_create_calls == 1);
    /* A read reusing a cached action id is a collision. */
    CHECK(strcmp(send("2,7\n"), "2,7,1\n") == 0);
}

/* ── pending deferred action ───────────────────────────────────── */

static void test_pending_busy(void) {
    reset_session();
    send("0,1,2\n");
    send("17,5\n");
    CHECK(proto_action_pending());
    CHECK(strcmp(send("17,6\n"), "17,6,20\n") == 0); /* BUSY */
    CHECK(strcmp(send("7,7\n"), "7,7,20\n") == 0);    /* BUSY across commands */
    CHECK(g_timer_create_calls == 1);                 /* no second timer */
}

static void test_pending_replay(void) {
    reset_session();
    send("0,1,2\n");
    send("17,5\n");
    /* Identical retry replays OK, never BUSY, never re-arms. */
    CHECK(strcmp(send("17,5\n"), "17,5,0\n") == 0);
    CHECK(g_timer_create_calls == 1);
}

static void test_pending_survives_session_reset(void) {
    reset_session();
    send("0,1,2\n");
    send("17,5\n");
    CHECK(proto_action_pending());

    proto_session_reset();                 /* disconnect: ring + handshake cleared */
    CHECK(proto_action_pending());         /* pending survives */

    send("0,1,2\n");                       /* fresh handshake */
    CHECK(strcmp(send("17,6\n"), "17,6,20\n") == 0); /* still BUSY */
}

static void test_pending_held_until_reboot(void) {
    reset_session();
    send("0,1,2\n");
    send("17,5\n");
    CHECK(proto_action_pending());

    stub_fire_deferred();                  /* the one-shot expires → esp_restart */
    CHECK(g_reset_calls == 1);
    CHECK(proto_action_pending());         /* held: the (stubbed) reboot did not clear it */

    /* A new deferred action is still rejected while the reboot is pending. */
    CHECK(strcmp(send("17,6\n"), "17,6,20\n") == 0);

    /* Simulate the real reboot clearing RAM state. */
    proto_action_clear_pending();
    CHECK(strcmp(send("17,7\n"), "17,7,0\n") == 0);
    CHECK(g_timer_create_calls == 2);
}

static void test_bootloader_success_holds_pending(void) {
    reset_session();
    send("0,1,2\n");
    send("7,5\n");
    CHECK(proto_action_pending());

    stub_fire_deferred();                  /* prep succeeds → force download + restart */
    CHECK(g_pending_during_prep);          /* held during the download handoff */
    CHECK(g_reset_calls == 1);
    CHECK(proto_action_pending());         /* held until the real reboot */
}

static void test_bootloader_prep_fail_reboots(void) {
    reset_session();
    send("0,1,2\n");
    g_download_fail = true;
    send("7,5\n");
    CHECK(proto_action_pending());

    stub_fire_deferred();
    CHECK(g_pending_during_prep);          /* held during the download handoff */
    CHECK(g_reset_calls == 1);             /* D12: normal reboot to recover USB */
    CHECK(g_timer_delete_calls == 1);      /* one-shot freed */
    CHECK(proto_action_pending());         /* held until the real reboot */

    proto_action_clear_pending();          /* simulate the real reboot */
}

/* ── scheduling failure ────────────────────────────────────────── */

static void test_scheduling_failure_create(void) {
    reset_session();
    send("0,1,2\n");
    g_timer_create_fail = true;
    CHECK(strcmp(send("17,5\n"), "17,5,13\n") == 0);
    CHECK(!proto_action_pending());
    CHECK(g_reset_calls == 0);
}

static void test_scheduling_failure_start(void) {
    reset_session();
    send("0,1,2\n");
    g_timer_start_fail = true;
    CHECK(strcmp(send("17,5\n"), "17,5,13\n") == 0);
    CHECK(!proto_action_pending());
    CHECK(g_reset_calls == 0);
    CHECK(g_timer_delete_calls == 1);      /* timer freed on the failed start */
}

static void test_scheduling_failure_replay(void) {
    reset_session();
    send("0,1,2\n");
    g_timer_create_fail = true;
    send("17,5\n");
    CHECK(g_timer_create_calls == 1);
    /* The recorded failure replays (no re-attempt). */
    CHECK(strcmp(send("17,5\n"), "17,5,13\n") == 0);
    CHECK(g_timer_create_calls == 1);
}

/* ── transmission failure ──────────────────────────────────────── */

static void test_transmission_failure_still_executes(void) {
    reset_session();
    send("0,1,2\n");                       /* handshake: one response captured */
    g_usb_send_fail = true;
    proto_feed((const uint8_t *) "17,5\n", 5);  /* ACK cannot be queued */

    /* The action is scheduled, and no second (contradictory) response is
     * emitted — only the handshake response remains. */
    CHECK(g_timer_create_calls == 1);
    CHECK(proto_action_pending());
    CHECK(stub_response_count() == 1);

    /* The action still executes on schedule. */
    stub_fire_deferred();
    CHECK(g_reset_calls == 1);
    CHECK(proto_action_pending());         /* held until the real reboot */
}

/* ── MODE / SPEED ──────────────────────────────────────────────── */

static void test_mode_ok_and_enum(void) {
    reset_session();
    send("0,1,2\n");
    CHECK(strcmp(send("4,2,2\n"), "4,2,0\n") == 0);   /* manual */
    CHECK(g_fan_set_mode_calls == 1);
    CHECK(strcmp(send("4,3,5\n"), "4,3,1\n") == 0);   /* non-enum */
    CHECK(g_fan_set_mode_calls == 1);                 /* no side effect */
}

static void test_speed_ok_and_range(void) {
    reset_session();
    send("0,1,2\n");
    CHECK(strcmp(send("5,2,80\n"), "5,2,0\n") == 0);
    CHECK(g_fan_set_speed_calls == 1);
    CHECK(strcmp(send("5,3,0\n"), "5,3,18\n") == 0);  /* below min */
    CHECK(strcmp(send("5,4,101\n"), "5,4,18\n") == 0); /* above max */
    CHECK(g_fan_set_speed_calls == 1);                 /* no side effect */
}

/* ── mirror states ─────────────────────────────────────────────── */

static void test_state_mirror_valid_zero(void) {
    reset_session();
    send("0,1,2\n");
    g_mirror_valid = true;
    g_mirror_present = true;
    g_mirror_c = 0.0f;
    CHECK(strcmp(send("2,2\n"),
        "2,2,0,3735928559,1,1,100,60,2200,1,0.00,1,0,0,0\n") == 0);
}

static void test_state_mirror_absent(void) {
    reset_session();
    send("0,1,2\n");
    g_mirror_valid = false;
    g_mirror_present = false;
    CHECK(strcmp(send("2,2\n"),
        "2,2,0,3735928559,1,1,100,60,2200,0,0.00,0,0,0,0\n") == 0);
}

static void test_state_mirror_present_no_reading(void) {
    reset_session();
    send("0,1,2\n");
    g_mirror_valid = false;
    g_mirror_present = true;
    CHECK(strcmp(send("2,2\n"),
        "2,2,0,3735928559,1,1,100,60,2200,0,0.00,1,0,0,0\n") == 0);
}

static void test_state_error_state_on_apply_failure(void) {
    reset_session();
    send("0,1,2\n");
    /* A26: while the fan hardware apply is pending, STATE answers ERROR_STATE
     * (13), never a success snapshot. */
    g_fan_apply_failed = true;
    CHECK(strcmp(send("2,2\n"), "2,2,13\n") == 0);
    g_fan_apply_failed = false;
    CHECK(strcmp(send("2,2\n"),
        "2,2,0,3735928559,1,1,100,60,2200,1,22.50,1,0,0,0\n") == 0);
}

/* ── malformed payload / correlation ───────────────────────────── */

static void test_payload_field_errors(void) {
    reset_session();
    send("0,1,2\n");
    /* Empty payload field and excessive field still correlate cmd/id. */
    CHECK(strcmp(send("5,2,,80\n"), "5,2,1\n") == 0);
    CHECK(strcmp(send("4,3,1,99\n"), "4,3,1\n") == 0);
}

static void test_malformed_unrecoverable(void) {
    reset_session();
    CHECK(strcmp(send("abc,def\n"), "0,0,1\n") == 0);
}

/* ── timeout recovery ──────────────────────────────────────────── */

static void test_timeout_recovery(void) {
    reset_session();
    send("0,1,2\n");

    proto_feed((const uint8_t *) "1", 1);  /* partial RESET prefix, no LF */
    CHECK(g_timer_create_calls == 0);

    stub_set_time(2 * 1000 * 1000);        /* past the stuck window */
    stub_response_clear();                 /* drop the handshake response */
    /* The discarded continuation "7,2\n" appended to "1" would read as RESET
     * (17,2); it must be discarded, never executed. */
    proto_feed((const uint8_t *) "7,2\n", 4);
    CHECK(g_timer_create_calls == 0);
    CHECK(stub_response_count() == 0);

    proto_feed((const uint8_t *) "7,3\n", 4);
    CHECK(g_timer_create_calls == 1);
    CHECK(strcmp(stub_response_at(0), "7,3,0\n") == 0);
}

/* ── deferred-action TX budget (F41) ───────────────────────────── */

static void test_deferred_tx_timeout(void) {
    reset_session();
    send("0,1,2\n");

    /* No pending action: the nominal bounded timeout. */
    CHECK(proto_action_tx_timeout_ms() == PROTO_ACK_SEND_TIMEOUT_MS);

    /* Schedule RESET at t=0 (200 ms reboot); the timeout is the nominal 100 ms. */
    send("17,5\n");
    CHECK(proto_action_pending());
    CHECK(proto_action_tx_timeout_ms() == PROTO_ACK_SEND_TIMEOUT_MS);

    /* Near the reboot the timeout is capped by the remaining time. */
    stub_set_time(150000);   /* 150 ms elapsed → 50 ms remaining */
    CHECK(proto_action_tx_timeout_ms() == 50);

    /* At/past the reboot: no transmission should be started. */
    stub_set_time(200000);
    CHECK(proto_action_tx_timeout_ms() == 0);
}

/* ── session isolation ─────────────────────────────────────────── */

static void test_session_isolation(void) {
    reset_session();
    send("0,1,2\n");       /* handshake */
    send("4,5,2\n");       /* MODE manual (executed, id 5 cached) */
    CHECK(g_fan_set_mode_calls == 1);

    proto_session_reset();  /* simulate a disconnect: handshake + cache cleared */

    /* A new command before re-handshake is refused, never executed. */
    CHECK(strcmp(send("4,6,1\n"), "4,6,2\n") == 0);
    CHECK(g_fan_set_mode_calls == 1);

    /* The old session's cached id is gone: id 5 can be reused without collision. */
    send("0,1,2\n");       /* re-handshake */
    CHECK(strcmp(send("17,5\n"), "17,5,0\n") == 0);
}

static void test_conn_pending_stops_dispatch(void) {
    reset_session();
    send("0,1,2\n");       /* handshake */

    /* A connection change arrives while feeding: the pending flag stops the
     * dispatch of further lines in the same chunk (A18.2). */
    g_conn_pending = true;
    stub_response_clear();
    proto_feed((const uint8_t *) "4,5,2\n", 6);  /* MODE manual */
    CHECK(g_fan_set_mode_calls == 0);            /* not dispatched */
    CHECK(stub_response_count() == 0);           /* no response emitted */
    g_conn_pending = false;

    /* Once the connection change is consumed, dispatch resumes normally. */
    CHECK(strcmp(send("4,7,2\n"), "4,7,0\n") == 0);
    CHECK(g_fan_set_mode_calls == 1);
}

/* ── response count and order ──────────────────────────────────── */

/* Capability flags: rpm, reset, bootloader always; mirror_sensor only when the
 * profile declares a temperature sensor (D18). */
static int expected_flags(void) {
    int flags = (1 << 0) | (1 << 2) | (1 << 3);
    if (fan_profile.hardware.has_temperature_sensor) {
        flags |= (1 << 1);
    }
    return flags;
}

static const char *capabilities_expected(void) {
    static char buf[64];
    snprintf(buf, sizeof(buf), "1,2,0,FAN,1,100,450,2200,%d\n", expected_flags());
    return buf;
}

static void test_response_order(void) {
    reset_session();
    const char *batch = "0,1,2\n1,2\n2,3\n";
    proto_feed((const uint8_t *) batch, strlen(batch));
    CHECK(stub_response_count() == 3);
    CHECK(strcmp(stub_response_at(0), "0,1,0,2,1,fan,0.1.0,3735928559\n") == 0);
    CHECK(strcmp(stub_response_at(1), capabilities_expected()) == 0);
    CHECK(strcmp(stub_response_at(2), "2,3,0,3735928559,1,1,100,60,2200,1,22.50,1,0,0,0\n") == 0);
}

/* ── complete wire contract ────────────────────────────────────── */

typedef struct {
    const char *name;
    const char *request;
    const char *expected;
} wire_case_t;

static const wire_case_t k_wire_cases[] = {
    { "STATE", "2,2\n",
      "2,2,0,3735928559,1,1,100,60,2200,1,22.50,1,0,0,0\n" },
    { "CONFIG_GET", "3,2\n",
      "3,2,0,0\n" },
    { "MODE", "4,2,1\n", "4,2,0\n" },
    { "SPEED", "5,2,80\n", "5,2,0\n" },
    { "BOOTLOADER", "7,2\n", "7,2,0\n" },
    { "RESET", "17,2\n", "17,2,0\n" },
};

static void test_wire_contract(void) {
    for (size_t i = 0; i < sizeof(k_wire_cases) / sizeof(k_wire_cases[0]); i++) {
        reset_session();
        proto_feed((const uint8_t *) "0,1,2\n", 6); /* handshake */
        const char *got = send(k_wire_cases[i].request);
        if (strcmp(got, k_wire_cases[i].expected) != 0) {
            printf("FAIL wire case %s:\n  got:  %s  want: %s",
                   k_wire_cases[i].name, got, k_wire_cases[i].expected);
            g_failures++;
        }
        g_checks++;
    }
}

/* CAPABILITIES has one profile-dependent field (the mirror_sensor flag), so it
 * is asserted semantically rather than with an exact string (D18). */
static void test_capabilities(void) {
    reset_session();
    proto_feed((const uint8_t *) "0,1,2\n", 6); /* handshake */
    const char *line = send("1,2\n");
    int flags = 0;
    CHECK(sscanf(line, "1,2,0,FAN,1,100,450,2200,%d", &flags) == 1);
    CHECK((flags & (1 << 0)) != 0);  /* rpm */
    CHECK((flags & (1 << 2)) != 0);  /* reset */
    CHECK((flags & (1 << 3)) != 0);  /* bootloader */
    CHECK(((flags & (1 << 1)) != 0) == fan_profile.hardware.has_temperature_sensor);
}

int main(void) {
    proto_session_init();

    test_handshake_compatible();
    test_handshake_incompatible();
    test_handshake_malformed();
    test_handshake_gate();
    test_handshake_revoke();
    test_handshake_collision();
    test_idempotency_replay();
    test_idempotency_collision();
    test_dispatch_collision_outside_cache();
    test_pending_busy();
    test_pending_replay();
    test_pending_survives_session_reset();
    test_pending_held_until_reboot();
    test_bootloader_success_holds_pending();
    test_bootloader_prep_fail_reboots();
    test_scheduling_failure_create();
    test_scheduling_failure_start();
    test_scheduling_failure_replay();
    test_transmission_failure_still_executes();
    test_mode_ok_and_enum();
    test_speed_ok_and_range();
    test_state_mirror_valid_zero();
    test_state_mirror_absent();
    test_state_mirror_present_no_reading();
    test_state_error_state_on_apply_failure();
    test_payload_field_errors();
    test_malformed_unrecoverable();
    test_timeout_recovery();
    test_deferred_tx_timeout();
    test_session_isolation();
    test_conn_pending_stops_dispatch();
    test_response_order();
    test_wire_contract();
    test_capabilities();

    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
