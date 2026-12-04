#pragma once

#include <stdint.h>

typedef struct rmt_channel_t *rmt_channel_handle_t;
typedef struct rmt_encoder_t *rmt_encoder_handle_t;

typedef enum {
    RMT_CLK_SRC_DEFAULT = 0,
} rmt_clock_source_t;

/* Minimal RMT symbol word (duration in ticks, level 0/1). */
typedef struct {
    uint32_t duration0;
    uint32_t level0;
    uint32_t duration1;
    uint32_t level1;
} rmt_symbol_word_t;
