// SPDX-License-Identifier: GPL-3.0-or-later
// Bit patterns of the chip-select backends, see cs_bits.h.

#include "cs_bits.h"

#define NUM_DIGITS 6

uint8_t cs_hc595_byte(uint8_t mask, bool reversed)
{
    uint8_t hw = 0;
    for (int d = 0; d < NUM_DIGITS; d++) {
        if (mask & (1u << d)) {
            hw |= 1u << (reversed ? NUM_DIGITS - 1 - d : d);
        }
    }
    return (uint8_t)((~hw & 0x3F) << 2);
}

uint8_t cs_expander_value(uint8_t mask)
{
    static const uint8_t bit[NUM_DIGITS] = {7, 6, 5, 2, 1, 0}; // v1: 0x7F, 0xBF, 0xDF, ...
    uint8_t v = 0xFF;
    for (int d = 0; d < NUM_DIGITS; d++) {
        if (mask & (1u << d)) {
            v &= (uint8_t)~(1u << bit[d]);
        }
    }
    return v;
}
