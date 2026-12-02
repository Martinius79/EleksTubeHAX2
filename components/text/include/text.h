// SPDX-License-Identifier: GPL-3.0-or-later
// Text on the digit displays: an own stroke font (geometry only, any size, anti-aliased) and a
// screen of two text rows across the six panels (one character per panel and row).

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TEXT_COLS 6 // characters per row: one per panel

// --- font and rasteriser (pure, host-tested) -------------------------------------------------

/** True if the font has a glyph for `c` (letters are upper case; others show as '?'). */
bool text_has_glyph(char c);

typedef struct {
    uint16_t w, h;   // character cell in pixels
    float stroke;    // line width in pixels
    uint16_t fg, bg; // RGB565
} text_style_t;

/**
 * Render rows [y0, y0 + rows) of character `c` in a cell of style->w x style->h pixels into
 * `out` (RGB565 big-endian, style->w * 2 bytes per row). ' ' gives an empty cell.
 */
void text_render_rows(char c, const text_style_t *style, uint16_t y0, uint16_t rows, uint8_t *out);

// --- screen on the panels (chips) ------------------------------------------------------------

typedef struct {
    char top[TEXT_COLS + 1];    // label row, left to right
    char bottom[TEXT_COLS + 1]; // value row
    uint16_t top_color, bottom_color;
} text_screen_t;

/** Draw a screen; only panels whose characters or colours changed are redrawn. */
esp_err_t text_show(const text_screen_t *screen);

/** Forget what is on the panels (the next text_show() draws everything). */
void text_invalidate(void);

#ifdef __cplusplus
}
#endif
