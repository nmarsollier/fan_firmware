#pragma once

#include <stdbool.h>

/* Initialise the subsystems.  Returns true when USB (the protocol transport) is
 * ready, so the caller knows whether to start the protocol (A27/A28).  The fan
 * and button are essential; NVS, LED, sensor and USB are non-fatal. */
bool setup_init(void);

/* Start the runtime loop task.  Retries a bounded number of times on a transient
 * creation failure; returns true once the periodic cycle is running (A27). */
bool setup_runtime_start(void);
