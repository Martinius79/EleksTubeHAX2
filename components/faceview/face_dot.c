// SPDX-License-Identifier: GPL-3.0-or-later
// Dots of the date from the colon of a face (see face_dot.h).

#include "face_dot.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define SCALE 1.25f  // larger than the dots of the colon: it stands next to a whole digit
#define GAP   0.005f // between the foot of the digits and the dot, in panel widths

static void unpack(const uint8_t *px, int c[3])
{
    int v = px[0] << 8 | px[1];
    c[0] = (v >> 11) * 255 / 31;
    c[1] = (v >> 5 & 63) * 255 / 63;
    c[2] = (v & 31) * 255 / 31;
}

void face_dot_find_row(face_dot_work_t *work, uint16_t w, uint16_t h, uint16_t y,
                       const uint8_t *row)
{
    int c[3];
    if (y == 0) {
        unpack(row, c);
        for (int k = 0; k < 3; k++) {
            work->bg[k] = (uint8_t)c[k];
        }
    }
    if (y < h / 2) {
        return;
    }
    for (uint16_t x = 0; x < w; x++) {
        unpack(row + 2 * x, c);
        int dist = abs(c[0] - work->bg[0]) + abs(c[1] - work->bg[1]) + abs(c[2] - work->bg[2]);
        int i = dist * FACE_DOT_STEPS / (3 * 255 + 1);
        if (work->step[i].n == 0) {
            work->step[i].x0 = work->step[i].x1 = x;
            work->step[i].y0 = y;
        }
        work->step[i].x0 = x < work->step[i].x0 ? x : work->step[i].x0;
        work->step[i].x1 = x > work->step[i].x1 ? x : work->step[i].x1;
        work->step[i].y1 = y;
        work->step[i].n++;
        work->step[i].sx += x;
        work->step[i].sy += y;
        work->total++;
    }
}

typedef struct {
    uint32_t n, sx, sy, box; // pixels, sums of their places, area of the box around them
    int w, h;                // of the box
} spot_t;

/** The pixels with a contrast of at least step `from`; false if they are no compact spot. */
static bool find_spot(const face_dot_work_t *work, int from, int max_size, spot_t *spot)
{
    int x0 = INT_MAX, x1 = -1, y0 = INT_MAX, y1 = -1;
    memset(spot, 0, sizeof(*spot));
    for (int i = from; i < FACE_DOT_STEPS; i++) {
        if (work->step[i].n == 0) {
            continue;
        }
        spot->n += work->step[i].n;
        spot->sx += work->step[i].sx;
        spot->sy += work->step[i].sy;
        x0 = work->step[i].x0 < x0 ? work->step[i].x0 : x0;
        x1 = work->step[i].x1 > x1 ? work->step[i].x1 : x1;
        y0 = work->step[i].y0 < y0 ? work->step[i].y0 : y0;
        y1 = work->step[i].y1 > y1 ? work->step[i].y1 : y1;
    }
    if (spot->n == 0) {
        return false;
    }
    spot->w = x1 - x0 + 1;
    spot->h = y1 - y0 + 1;
    spot->box = (uint32_t)(spot->w * spot->h);
    return spot->w >= 3 && spot->h >= 3 && spot->w <= max_size && spot->h <= max_size &&
           2 * spot->w <= 3 * spot->h && 2 * spot->h <= 3 * spot->w &&
           spot->n * 7 >= spot->box; // a ring (neon outlines) covers a fifth of it and more
}

/** The strongest contrast, ignoring a few stray pixels. */
static int top_step(const face_dot_work_t *work)
{
    int top = FACE_DOT_STEPS - 1;
    for (uint32_t seen = 0; top > 0; top--) {
        seen += work->step[top].n;
        if (seen > 4 + work->total / 2000) {
            break;
        }
    }
    return top;
}

void face_dot_place(face_dot_t *dot, const face_dot_work_t *digit)
{
    int top = top_step(digit), foot = dot->h * 17 / 20;
    if (top > 0) {
        foot = 0;
        for (int i = (top * 3 + 4) / 5; i < FACE_DOT_STEPS; i++) {
            if (digit->step[i].n && digit->step[i].y1 > foot) {
                foot = digit->step[i].y1;
            }
        }
    }
    float r = dot->r * SCALE;
    dot->scale = SCALE;
    dot->x = dot->w - 3 - r;
    dot->y = fminf(foot + GAP * dot->w + r, dot->h - 2 - r); // below the digit, on the panel
}

bool face_dot_found(const face_dot_work_t *work, uint16_t w, uint16_t h, face_dot_t *dot)
{
    int top = top_step(work);
    if (top == 0) {
        return false;
    }
    spot_t spot;
    int from = (top * 3 + 4) / 5; // stricter if a bright glow comes along
    while (!find_spot(work, from, w / 4, &spot)) {
        if (++from > top) {
            return false;
        }
    }
    memset(dot, 0, sizeof(*dot));
    dot->w = w;
    dot->h = h;
    dot->cx = (float)spot.sx / spot.n;
    dot->cy = (float)spot.sy / spot.n;
    dot->r = (spot.w + spot.h) / 4.0f;
    dot->square = spot.n * 100 > spot.box * 88; // a circle covers 79 %
    float reach = fminf(w / 2.0f, FACE_DOT_BINS - 1);
    dot->reach = (uint16_t)fminf(reach, h - dot->cy);
    return true;
}

static float distance(const face_dot_t *dot, float dx, float dy)
{
    dx = fabsf(dx);
    dy = fabsf(dy);
    return dot->square ? fmaxf(dx, dy) : sqrtf(dx * dx + dy * dy);
}

void face_dot_measure_row(face_dot_work_t *work, const face_dot_t *dot, uint16_t y,
                          const uint8_t *row, bool blank)
{
    float dy = y - dot->cy;
    if (dy < -0.5f || dy >= dot->reach) { // the lower side only: above is the other dot
        return;
    }
    for (uint16_t x = 0; x < dot->w; x++) {
        float dist = distance(dot, x - dot->cx, dy);
        if (dist >= dot->reach) {
            continue;
        }
        int c[3], bin = (int)dist;
        unpack(row + 2 * x, c);
        for (int k = 0; k < 3; k++) {
            work->sum[bin][k] += blank ? -c[k] : c[k];
        }
        if (!blank) {
            work->n[bin]++;
        }
    }
}

void face_dot_finish(const face_dot_work_t *work, face_dot_t *dot)
{
    for (int i = 0; i < FACE_DOT_BINS; i++) {
        for (int k = 0; k < 3; k++) {
            dot->delta[i][k] = work->n[i] ? (int16_t)(work->sum[i][k] / (int32_t)work->n[i]) : 0;
        }
    }
}

void face_dot_plain(face_dot_t *dot, uint16_t w, uint16_t h, uint16_t color)
{
    memset(dot, 0, sizeof(*dot));
    dot->w = w;
    dot->h = h;
    dot->r = w / 14.0f;
    dot->reach = (uint16_t)(dot->r + 1);
    const uint8_t px[2] = {(uint8_t)(color >> 8), (uint8_t)color};
    int c[3];
    unpack(px, c);
    for (int i = 0; i < dot->reach; i++) {
        for (int k = 0; k < 3; k++) {
            dot->delta[i][k] = (int16_t)c[k];
        }
    }
}

/** Threshold of ordered dithering (8x8 Bayer matrix, 0..63), as in tools/facegen/common.py. */
static int bayer(unsigned x, unsigned y)
{
    unsigned v = 0;
    for (int bit = 0; bit < 3; bit++) {
        unsigned bx = x >> bit & 1, by = y >> bit & 1;
        v = v * 4 + (by ? 3 - bx : 2 * bx);
    }
    return (int)v;
}

void face_dot_draw_row(const face_dot_t *dot, uint16_t y, uint8_t *row)
{
    static const int LEVELS[3] = {31, 63, 31};
    float dy = (y - dot->y) / dot->scale; // in pixels of the measured dot
    if (fabsf(dy) >= dot->reach) {
        return;
    }
    for (uint16_t x = 0; x < dot->w; x++) {
        float dist = distance(dot, (x - dot->x) / dot->scale, dy);
        if (dist >= dot->reach) {
            continue;
        }
        // between the middles of two bins; the last third of the glow fades out
        float at = fmaxf(dist - 0.5f, 0), fade = 3 * (1 - dist / dot->reach);
        int i = (int)at, next = i + 1 < dot->reach ? i + 1 : i, c[3];
        fade = fade > 1 || dist < dot->r ? 1 : fade;
        unpack(row + 2 * x, c);
        for (int k = 0; k < 3; k++) {
            float d = dot->delta[i][k] + (dot->delta[next][k] - dot->delta[i][k]) * (at - i);
            float v = fminf(fmaxf(c[k] + d * fade, 0), 255);
            int level = (int)(v / 255 * LEVELS[k] + (bayer(x, y) + 0.5f) / 64);
            c[k] = level < LEVELS[k] ? level : LEVELS[k];
        }
        uint16_t v = (uint16_t)(c[0] << 11 | c[1] << 5 | c[2]);
        row[2 * x] = (uint8_t)(v >> 8);
        row[2 * x + 1] = (uint8_t)v;
    }
}
