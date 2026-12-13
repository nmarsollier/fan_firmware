/* runtime_internal.h — internal API shared among the runtime files (and the
 * host test seam). */

#pragma once

/*
 * Execute one control tick: the essential fan/button control.  Runs in its own
 * task, isolated from the blocking sensor/LED (F12).
 */
void runtime_control_tick(void);

/*
 * Execute one peripheral tick: the mirror-sensor read and the status-LED update.
 * Runs in a separate task because these may block on synchronous 1-wire/RMT
 * transactions (F12).
 */
void runtime_peripheral_tick(void);
