#pragma once

/* Host no-op: the ROM download-force register write has no effect in the test. */
#define REG_SET_BIT(reg, bit) ((void) (reg), (void) (bit))
