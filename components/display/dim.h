// SPDX-License-Identifier: GPL-3.0-or-later
// Dimming logic (pure, host-tested): split a brightness level into what the enable pin does and
// what has to be done to the pixels, and scale RGB565 pixels.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "board.h"

typedef struct {
    uint8_t pin;    // enable pin level: 0 = off, 255 = fully on, between = PWM
    uint8_t pixels; // software scaling: 255 = unchanged
} dim_plan_t;

typedef struct {
    uint8_t level;
    uint16_t r[32], g[64], b[32]; // scaled channel, already shifted into place
} dim_lut_t;

/** How to reach `level` with the board's hardware. `allow_hw` false = never dim by PWM. */
dim_plan_t dim_plan(board_dim_mode_t mode, bool on, uint8_t level, bool allow_hw);

/** PWM duty for `level` in 0..2^bits (2^bits = permanently on). */
uint32_t dim_duty(uint8_t level, unsigned bits);

void dim_lut_build(dim_lut_t *lut, uint8_t level);
uint16_t dim_color(const dim_lut_t *lut, uint16_t rgb565);

/** Scale big-endian RGB565 pixels in place. */
void dim_pixels(const dim_lut_t *lut, uint8_t *data, size_t len);
