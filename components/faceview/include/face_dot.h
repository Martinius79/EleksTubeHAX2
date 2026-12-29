// SPDX-License-Identifier: GPL-3.0-or-later
// The dots of the date ("29.12.26"), made from the colon of a face: colour, size and glow of its
// lower dot are measured and drawn below the right end of a digit, like the decimal point
// of a nixie tube. Costs no space in the face files. Pure, host-tested.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FACE_DOT_STEPS 16
#define FACE_DOT_BINS  72 // reach of the glow in pixels

typedef struct {
    uint16_t w, h;
    float cx, cy;                    // centre of the lower dot of the colon
    float r;                         // half its size
    float x, y;                      // centre of the dot to draw
    float scale;                     // its size compared with the dot of the colon
    bool square;                     // segment faces; else round
    uint16_t reach;                  // where the glow ends
    int16_t delta[FACE_DOT_BINS][3]; // change of colour (0..255) by the distance from the centre
} face_dot_t;

/** Needed while measuring only. Start with a zeroed struct. */
typedef struct {
    uint8_t bg[3]; // first pixel (a corner): the background
    uint32_t total;
    struct {
        uint32_t n, sx, sy;
        uint16_t x0, x1, y0, y1;
    } step[FACE_DOT_STEPS]; // pixels of the lower half by their contrast to the background
    int32_t sum[FACE_DOT_BINS][3];
    uint32_t n[FACE_DOT_BINS];
} face_dot_work_t;

/** Step 1: every row of the colon or a digit (full canvas, RGB565 big-endian), from the top. */
void face_dot_find_row(face_dot_work_t *work, uint16_t w, uint16_t h, uint16_t y,
                       const uint8_t *row);

/** Step 2: false if the lower half does not hold one compact dot (then use face_dot_plain()). */
bool face_dot_found(const face_dot_work_t *work, uint16_t w, uint16_t h, face_dot_t *dot);

/** Step 3: every row of the colon (`blank` = false) and of the blank glyph (true; none: black). */
void face_dot_measure_row(face_dot_work_t *work, const face_dot_t *dot, uint16_t y,
                          const uint8_t *row, bool blank);

/** Step 4. */
void face_dot_finish(const face_dot_work_t *work, face_dot_t *dot);

/** A flat dot in one colour (RGB565), for faces without a colon. */
void face_dot_plain(face_dot_t *dot, uint16_t w, uint16_t h, uint16_t color);

/** Place the dot (measured or plain) below a digit that went through step 1 with its own `work`. */
void face_dot_place(face_dot_t *dot, const face_dot_work_t *digit);

/** Draw the dot into row `y` of a digit (full canvas). */
void face_dot_draw_row(const face_dot_t *dot, uint16_t y, uint8_t *row);

#ifdef __cplusplus
}
#endif
