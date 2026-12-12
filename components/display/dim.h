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
    uint16_t v[64]; // dimmed channel value in 1/32 steps (red and blue use the first 32)
} dim_lut_t;

/** Place of the next pixel of an area on the panel (the dither pattern depends on it). */
typedef struct {
    uint16_t x, y, w;
    uint16_t col, row;
} dim_area_t;

/** How to reach `level` with the board's hardware. `allow_hw` false = never dim by PWM. */
dim_plan_t dim_plan(board_dim_mode_t mode, bool on, uint8_t level, bool allow_hw);

/** PWM duty for `level` in 0..2^bits (2^bits = permanently on). */
uint32_t dim_duty(uint8_t level, unsigned bits);

/** Table for `level`: 0 black .. 255 unchanged, in between the same light as that PWM level. */
void dim_lut_build(dim_lut_t *lut, uint8_t level);

/** Start an area of width `w` at x, y. */
void dim_area_begin(dim_area_t *a, uint16_t x, uint16_t y, uint16_t w);

/** Dim the next big-endian RGB565 pixels of the area in place. */
void dim_pixels(const dim_lut_t *lut, dim_area_t *a, uint8_t *data, size_t len);
