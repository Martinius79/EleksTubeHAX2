// SPDX-License-Identifier: GPL-3.0-or-later
// Layout helpers and scene rendering, see text.h (pure, host-tested).

#include <ctype.h>
#include <string.h>

#include "text.h"

uint16_t text_cell_w(uint16_t h)
{
    return (uint16_t)(h * 0.62f + 0.5f);
}

uint16_t text_advance(uint16_t h)
{
    uint16_t gap = (uint16_t)(h * 0.2f + 0.5f);
    return text_cell_w(h) + (gap ? gap : 1);
}

uint16_t text_width(uint16_t h, size_t n)
{
    return n ? (uint16_t)((n - 1) * text_advance(h) + text_cell_w(h)) : 0;
}

static float stroke_for(uint16_t h)
{
    float s = h * 0.12f;
    return s < 1.5f ? 1.5f : s;
}

// --- wrap and marquee ------------------------------------------------------------------------

/** Length of the next word: up to a space, or up to and including a '-' or '.'. */
static size_t token_len(const char *p)
{
    size_t t = 0;
    while (p[t] && p[t] != ' ') {
        char c = p[t++];
        if (c == '-' || c == '.') {
            break;
        }
    }
    return t;
}

int text_wrap(const char *s, int cols, char lines[][TEXT_LINE_MAX + 1], int max_lines)
{
    cols = cols > TEXT_LINE_MAX ? TEXT_LINE_MAX : cols;
    if (cols < 1 || max_lines < 1) {
        return 0;
    }
    int line = 0, len = 0;
    bool sep = false; // a space separates the next word from the line
    lines[0][0] = '\0';
    for (const char *p = s; *p;) {
        if (*p == ' ') {
            sep = len > 0;
            p++;
            continue;
        }
        size_t t = token_len(p);
        if (len > 0 && len + (sep ? 1 : 0) + (int)t > cols) {
            if (line + 1 >= max_lines) {
                return line + 1;
            }
            lines[++line][0] = '\0';
            len = 0;
            sep = false;
        }
        if (sep) {
            lines[line][len++] = ' ';
            sep = false;
        }
        for (size_t i = 0; i < t; i++) {
            if (len == cols) { // a word longer than a line
                lines[line][len] = '\0';
                if (line + 1 >= max_lines) {
                    return line + 1;
                }
                line++;
                len = 0;
            }
            lines[line][len++] = p[i];
        }
        lines[line][len] = '\0';
        p += t;
    }
    return len > 0 || line > 0 ? line + 1 : 0;
}

#define MARQUEE_PAUSE 4 // steps at the start and at the end

void text_marquee(const char *s, int cols, uint32_t ms, uint32_t step_ms, char *out)
{
    size_t n = strlen(s);
    memset(out, ' ', (size_t)cols);
    out[cols] = '\0';
    size_t off = 0, pad = 0, count = n;
    if (n <= (size_t)cols) {
        pad = ((size_t)cols - n) / 2;
    } else {
        uint32_t shifts = (uint32_t)(n - (size_t)cols);
        uint32_t period = shifts + 2 * MARQUEE_PAUSE;
        uint32_t k = (ms / (step_ms ? step_ms : 1)) % period;
        off = k <= MARQUEE_PAUSE ? 0 : k - MARQUEE_PAUSE;
        off = off > shifts ? shifts : off;
        count = (size_t)cols;
    }
    for (size_t i = 0; i < count; i++) {
        out[pad + i] = (char)toupper((unsigned char)s[off + i]);
    }
}

// --- scenes ----------------------------------------------------------------------------------

static int scale_pos(int v, uint32_t f, int offset)
{
    int64_t p = (int64_t)v * f;
    return offset + (int)(p >= 0 ? (p + 500) / 1000 : (p - 500) / 1000);
}

static uint16_t scale_size(uint16_t v, uint32_t f)
{
    uint32_t r = ((uint32_t)v * f + 500) / 1000;
    return (uint16_t)(v && !r ? 1 : r);
}

void text_scene_scale(text_scene_t *sc, uint16_t from_w, uint16_t from_h, uint16_t to_w,
                      uint16_t to_h)
{
    if (!sc || !from_w || !from_h || (from_w == to_w && from_h == to_h)) {
        return;
    }
    uint32_t fx = (uint32_t)to_w * 1000 / from_w, fy = (uint32_t)to_h * 1000 / from_h;
    uint32_t f = fx < fy ? fx : fy; // permille
    int ox = ((int)to_w - (int)scale_size(from_w, f)) / 2;
    int oy = ((int)to_h - (int)scale_size(from_h, f)) / 2;
    for (uint8_t i = 0; i < sc->count; i++) {
        text_el_t *e = &sc->el[i];
        e->x = (int16_t)scale_pos(e->x, f, ox);
        e->y = (int16_t)scale_pos(e->y, f, oy);
        e->w = scale_size(e->w, f);
        e->h = scale_size(e->h, f);
        if (e->thick) {
            e->thick = (uint8_t)scale_size(e->thick, f);
        }
    }
}

void text_scene_clear(text_scene_t *sc, uint16_t bg)
{
    memset(sc, 0, sizeof(*sc));
    sc->bg = bg;
}

static text_el_t *add(text_scene_t *sc)
{
    if (sc->count >= TEXT_SCENE_ELEMENTS) {
        return NULL;
    }
    return &sc->el[sc->count++];
}

uint16_t text_scene_text(text_scene_t *sc, int x, int y, uint16_t h, uint16_t color, const char *s)
{
    text_el_t *e = add(sc);
    if (!e) {
        return 0;
    }
    e->kind = TEXT_EL_TEXT;
    e->x = (int16_t)x;
    e->y = (int16_t)y;
    e->h = h;
    e->color = color;
    strncpy(e->text, s, TEXT_RUN); // zero-filled: scenes stay comparable
    return text_width(h, strlen(e->text));
}

void text_scene_text_centred(text_scene_t *sc, uint16_t panel_w, int y, uint16_t h, uint16_t color,
                             const char *s)
{
    size_t n = strlen(s);
    n = n > TEXT_RUN ? TEXT_RUN : n;
    text_scene_text(sc, ((int)panel_w - (int)text_width(h, n)) / 2, y, h, color, s);
}

/** Fill in a box element field by field (the scene is zeroed, padding stays zero). */
static void box(text_scene_t *sc, uint8_t kind, int x, int y, uint16_t w, uint16_t h, uint8_t thick,
                uint16_t color)
{
    text_el_t *e = add(sc);
    if (e) {
        e->kind = kind;
        e->thick = thick;
        e->color = color;
        e->x = (int16_t)x;
        e->y = (int16_t)y;
        e->w = w;
        e->h = h;
    }
}

void text_scene_rect(text_scene_t *sc, int x, int y, uint16_t w, uint16_t h, uint16_t color)
{
    box(sc, TEXT_EL_RECT, x, y, w, h, 0, color);
}

void text_scene_frame(text_scene_t *sc, int x, int y, uint16_t w, uint16_t h, uint8_t thick,
                      uint16_t color)
{
    box(sc, TEXT_EL_FRAME, x, y, w, h, thick, color);
}

static void fill(uint8_t *row, uint16_t width, int x0, int x1, uint16_t color)
{
    x0 = x0 < 0 ? 0 : x0;
    x1 = x1 > width ? width : x1;
    for (int x = x0; x < x1; x++) {
        row[2 * x] = color >> 8;
        row[2 * x + 1] = color & 0xFF;
    }
}

void text_scene_render_rows(const text_scene_t *sc, uint16_t width, uint16_t y0, uint16_t rows,
                            uint8_t *out)
{
    for (uint16_t r = 0; r < rows; r++) {
        int y = y0 + r;
        uint8_t *row = out + (size_t)r * width * 2;
        fill(row, width, 0, width, sc->bg);
        for (int i = 0; i < sc->count; i++) {
            const text_el_t *e = &sc->el[i];
            if (y < e->y || y >= e->y + e->h) {
                continue;
            }
            if (e->kind == TEXT_EL_RECT) {
                fill(row, width, e->x, e->x + e->w, e->color);
            } else if (e->kind == TEXT_EL_FRAME) {
                if (y < e->y + e->thick || y >= e->y + e->h - e->thick) {
                    fill(row, width, e->x, e->x + e->w, e->color);
                } else {
                    fill(row, width, e->x, e->x + e->thick, e->color);
                    fill(row, width, e->x + e->w - e->thick, e->x + e->w, e->color);
                }
            } else {
                text_style_t st = {
                    .w = text_cell_w(e->h), .h = e->h, .stroke = stroke_for(e->h), .fg = e->color};
                uint16_t adv = text_advance(e->h);
                for (int c = 0; c < TEXT_RUN && e->text[c]; c++) {
                    text_blend_row(e->text[c], &st, (uint16_t)(y - e->y), row, e->x + c * adv,
                                   width);
                }
            }
        }
    }
}

static void widen(const text_el_t *e, int *lo, int *hi)
{
    if (e->y < *lo) {
        *lo = e->y;
    }
    if (e->y + e->h > *hi) {
        *hi = e->y + e->h;
    }
}

bool text_scene_diff(const text_scene_t *a, const text_scene_t *b, uint16_t height, uint16_t *y0,
                     uint16_t *y1)
{
    int lo = height, hi = 0;
    if (a->bg != b->bg) {
        lo = 0;
        hi = height;
    }
    int n = a->count > b->count ? a->count : b->count;
    for (int i = 0; i < n; i++) {
        bool in_a = i < a->count, in_b = i < b->count;
        if (in_a && in_b && memcmp(&a->el[i], &b->el[i], sizeof(text_el_t)) == 0) {
            continue;
        }
        if (in_a) {
            widen(&a->el[i], &lo, &hi);
        }
        if (in_b) {
            widen(&b->el[i], &lo, &hi);
        }
    }
    lo = lo < 0 ? 0 : lo;
    hi = hi > height ? height : hi;
    if (lo >= hi) {
        return false;
    }
    *y0 = (uint16_t)lo;
    *y1 = (uint16_t)hi;
    return true;
}
