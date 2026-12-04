#pragma once

#include <stdint.h>
#include <stddef.h>

uint8_t onewire_crc8(uint8_t init_crc, uint8_t *input, size_t input_size);
