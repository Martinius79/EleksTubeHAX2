// SPDX-License-Identifier: GPL-3.0-or-later
// Bit patterns of the chip-select backends (pure logic, host-tested).

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Byte for the 74HC595 (shifted out LSB first, as v1 does): the six display CS lines sit on
 * Q5..Q0 for digits 0..5 and are active low; Q7 / Q6 stay low. `reversed` mirrors the digits
 * (PunkCyber, Xunfeng).
 */
uint8_t cs_hc595_byte(uint8_t mask, bool reversed);

/**
 * Value of the MarvelTubes Mini IO expander's CS register (0x00): one active-low line per digit
 * on bits 7, 6, 5, 2, 1, 0 for digits 0..5; the other bits stay high.
 */
uint8_t cs_expander_value(uint8_t mask);

#ifdef __cplusplus
}
#endif
