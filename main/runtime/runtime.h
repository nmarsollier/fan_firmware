#pragma once

#include <stdbool.h>

/* Initialise the subsystems.  Returns true when USB (the protocol transport) is
 * ready, so the caller knows whether to start the protocol (A27/A28).  The fan
 * and button are essential; NVS, LED, sensor and USB are non-fatal. */
bool setup_init(void);

/* Start the runtime tasks (control + peripheral, F12).  Each task's creation is
 * retried a bounded number of times; on exhaustion the device reboots (F19).
 * Returns true once both tasks are running. */
bool setup_runtime_start(void);
