// SPDX-License-Identifier: GPL-3.0-or-later
// Text on the digit displays: an own stroke font (geometry only, any size, anti-aliased), simple
// layout helpers (word wrap, marquee) and "scenes": what one panel shows, as a short list of
// text runs, rectangles and frames. A scene is rendered row by row (pure, host-tested) and drawn
// on a panel; only the rows that changed since the last scene of that panel are sent.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TEXT_PANELS 6 // panels, column 0 = leftmost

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

/**
 * Blend row `cell_y` of character `c` (style->bg is ignored) over a pixel row `row` of `width`
 * pixels, with the cell's left edge at x (may be partly outside: clipped).
 */
void text_blend_row(char c, const text_style_t *style, uint16_t cell_y, uint8_t *row, int x,
                    uint16_t width);

// --- layout (pure) ---------------------------------------------------------------------------

/** Cell width for a character height (the font's aspect ratio). */
uint16_t text_cell_w(uint16_t h);

/** Horizontal advance per character for a character height (cell + gap). */
uint16_t text_advance(uint16_t h);

/** Width in pixels of `n` characters of height h. */
uint16_t text_width(uint16_t h, size_t n);

#define TEXT_LINE_MAX 24 // characters per wrapped line (+ NUL)

/**
 * Break `s` into at most `max_lines` lines of at most `cols` characters: at spaces, after '-' or
 * '.' (IP addresses), and inside a word only if it does not fit at all. Returns the number of
 * lines; text that does not fit is cut.
 */
int text_wrap(const char *s, int cols, char lines[][TEXT_LINE_MAX + 1], int max_lines);

/**
 * Marquee: the `cols` characters of `s` shown at time `ms` (upper case). Text up to `cols`
 * characters is centred and still; longer text pauses, scrolls one character per `step_ms`,
 * pauses at the end and starts again.
 */
void text_marquee(const char *s, int cols, uint32_t ms, uint32_t step_ms, char *out);

// --- scenes (rendering pure, drawing on the chips) -------------------------------------------

#define TEXT_SCENE_ELEMENTS 14
#define TEXT_RUN            TEXT_LINE_MAX // characters per text element

typedef enum {
    TEXT_EL_TEXT,  // `text` from (x, y), characters of height h
    TEXT_EL_RECT,  // filled rectangle
    TEXT_EL_FRAME, // rectangle outline, `thick` pixels wide
} text_el_kind_t;

typedef struct {
    uint8_t kind;
    uint8_t thick;
    uint16_t color;
    int16_t x, y;
    uint16_t w, h; // TEXT_EL_TEXT: w unused, h = character height
    char text[TEXT_RUN + 1];
} text_el_t;

typedef struct {
    uint16_t bg;
    uint8_t count;
    text_el_t el[TEXT_SCENE_ELEMENTS];
} text_scene_t;

/** Empty scene (also clears padding, so scenes can be compared with memcmp). */
void text_scene_clear(text_scene_t *sc, uint16_t bg);

/** Add text at (x, y); returns its width in pixels. Extra elements are ignored. */
uint16_t text_scene_text(text_scene_t *sc, int x, int y, uint16_t h, uint16_t color, const char *s);

/** Add text centred horizontally in a panel of width `panel_w`. */
void text_scene_text_centred(text_scene_t *sc, uint16_t panel_w, int y, uint16_t h, uint16_t color,
                             const char *s);

void text_scene_rect(text_scene_t *sc, int x, int y, uint16_t w, uint16_t h, uint16_t color);

void text_scene_frame(text_scene_t *sc, int x, int y, uint16_t w, uint16_t h, uint8_t thick,
                      uint16_t color);

/** Render rows [y0, y0 + rows) of a panel `width` pixels wide into `out` (RGB565 BE). */
void text_scene_render_rows(const text_scene_t *sc, uint16_t width, uint16_t y0, uint16_t rows,
                            uint8_t *out);

/**
 * Rows that differ between two scenes: [*y0, *y1). Returns false if the scenes look the same.
 * `height` is the panel height (a different background changes every row).
 */
bool text_scene_diff(const text_scene_t *a, const text_scene_t *b, uint16_t height, uint16_t *y0,
                     uint16_t *y1);

/**
 * Scenes are laid out for TEXT_LAYOUT_W x TEXT_LAYOUT_H panels; text_scene_show() scales them
 * to other panel sizes (80x160: factor 0.59, centred), so line breaks and positions stay those
 * of the large panels.
 */
#define TEXT_LAYOUT_W 135
#define TEXT_LAYOUT_H 240

/**
 * Scale a scene laid out for from_w x from_h uniformly (the smaller of both factors) into
 * to_w x to_h, centred. Sizes stay at least 1 pixel.
 */
void text_scene_scale(text_scene_t *sc, uint16_t from_w, uint16_t from_h, uint16_t to_w,
                      uint16_t to_h);

/** Draw a scene on panel `col` (0 = leftmost); only changed rows are sent. */
esp_err_t text_scene_show(int col, const text_scene_t *sc);

/** Forget what is on the panels (the next text_scene_show() draws everything). */
void text_invalidate(void);

#ifdef __cplusplus
}
#endif
