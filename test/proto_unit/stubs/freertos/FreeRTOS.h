#pragma once

#include <stdint.h>
#include <stddef.h>

/* Single-threaded host stub: critical sections are no-ops that still reference
 * their lock argument so production code compiles without unused-variable
 * warnings. */
typedef int portMUX_TYPE;

#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(mux) ((void) (mux))
#define portEXIT_CRITICAL(mux)  ((void) (mux))

/* Types and constants used by the fan/buttons modules. */
typedef unsigned int TickType_t;
typedef int BaseType_t;

#define pdTRUE  1
#define pdFALSE 0
#define pdPASS  1
#define pdFAIL  0
#define portMAX_DELAY ((TickType_t) -1)
#define pdMS_TO_TICKS(x) ((TickType_t) (x))
