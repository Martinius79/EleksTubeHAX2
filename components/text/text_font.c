// SPDX-License-Identifier: GPL-3.0-or-later
// Stroke font of this project: every character is a few polylines in a unit box (0..100), drawn
// with round caps and joins. Original geometry, like the clock faces (D-018).

#include <math.h>
#include <string.h>

#include "text.h"

#define UP  255 // pen up: next point starts a new stroke
#define END 254

typedef struct {
    char c;
    const uint8_t *p; // u, v pairs (0..100); UP between strokes; END
} glyph_t;

#define G(ch, ...)                                                                                 \
    {                                                                                              \
        ch, (const uint8_t[])                                                                      \
        {                                                                                          \
            __VA_ARGS__, END                                                                       \
        }                                                                                          \
    }

// clang-format off
static const glyph_t GLYPHS[] = {
    G('A', 0,100, 0,30, 30,0, 70,0, 100,30, 100,100, UP, 0,55, 100,55),
    G('B', 0,50, 80,50, 100,64, 100,86, 80,100, 0,100, 0,0, 72,0, 92,12, 92,38, 80,50),
    G('C', 100,12, 86,0, 20,0, 0,20, 0,80, 20,100, 86,100, 100,88),
    G('D', 0,0, 0,100, 64,100, 100,70, 100,30, 64,0, 0,0),
    G('E', 100,0, 0,0, 0,100, 100,100, UP, 0,50, 76,50),
    G('F', 100,0, 0,0, 0,100, UP, 0,50, 76,50),
    G('G', 100,12, 86,0, 20,0, 0,20, 0,80, 20,100, 86,100, 100,86, 100,56, 56,56),
    G('H', 0,0, 0,100, UP, 100,0, 100,100, UP, 0,50, 100,50),
    G('I', 50,0, 50,100, UP, 22,0, 78,0, UP, 22,100, 78,100),
    G('J', 100,0, 100,80, 80,100, 20,100, 0,80),
    G('K', 0,0, 0,100, UP, 100,0, 0,58, UP, 30,40, 100,100),
    G('L', 0,0, 0,100, 100,100),
    G('M', 0,100, 0,0, 50,56, 100,0, 100,100),
    G('N', 0,100, 0,0, 100,100, 100,0),
    G('O', 20,0, 80,0, 100,20, 100,80, 80,100, 20,100, 0,80, 0,20, 20,0),
    G('P', 0,100, 0,0, 80,0, 100,15, 100,40, 80,55, 0,55),
    G('Q', 20,0, 80,0, 100,20, 100,80, 80,100, 20,100, 0,80, 0,20, 20,0, UP, 62,70, 100,100),
    G('R', 0,100, 0,0, 80,0, 100,15, 100,40, 80,55, 0,55, UP, 46,55, 100,100),
    G('S', 100,10, 86,0, 14,0, 0,14, 0,36, 14,50, 86,50, 100,64, 100,86, 86,100, 14,100, 0,90),
    G('T', 0,0, 100,0, UP, 50,0, 50,100),
    G('U', 0,0, 0,80, 20,100, 80,100, 100,80, 100,0),
    G('V', 0,0, 50,100, 100,0),
    G('W', 0,0, 24,100, 50,44, 76,100, 100,0),
    G('X', 0,0, 100,100, UP, 100,0, 0,100),
    G('Y', 0,0, 50,50, 100,0, UP, 50,50, 50,100),
    G('Z', 0,0, 100,0, 0,100, 100,100),
    G('0', 20,0, 80,0, 100,20, 100,80, 80,100, 20,100, 0,80, 0,20, 20,0, UP, 80,22, 20,78),
    G('1', 24,20, 56,0, 56,100, UP, 24,100, 86,100),
    G('2', 0,15, 15,0, 85,0, 100,15, 100,40, 85,52, 15,60, 0,75, 0,100, 100,100),
    G('3', 0,10, 15,0, 85,0, 100,14, 100,36, 85,50, 36,50, UP, 85,50, 100,64, 100,86, 85,100,
       15,100, 0,90),
    G('4', 76,100, 76,0, 0,70, 100,70),
    G('5', 100,0, 4,0, 0,48, 80,48, 100,62, 100,86, 86,100, 14,100, 0,90),
    G('6', 90,0, 30,0, 0,30, 0,86, 14,100, 86,100, 100,86, 100,62, 86,50, 0,50),
    G('7', 0,0, 100,0, 36,100),
    G('8', 15,0, 85,0, 100,12, 100,38, 85,50, 15,50, 0,38, 0,12, 15,0, UP, 15,50, 0,62, 0,88,
       15,100, 85,100, 100,88, 100,62, 85,50),
    G('9', 10,100, 70,100, 100,70, 100,14, 86,0, 14,0, 0,14, 0,38, 14,50, 100,50),
    G(':', 50,28, UP, 50,72),
    G('-', 18,50, 82,50),
    G('+', 50,24, 50,76, UP, 24,50, 76,50),
    G('.', 50,100),
    G('/', 100,0, 0,100),
    G('<', 90,10, 10,50, 90,90),
    G('>', 10,10, 90,50, 10,90),
    G('%', 100,0, 0,100, UP, 12,4, 28,4, 36,12, 36,28, 28,36, 12,36, 4,28, 4,12, 12,4,
       UP, 72,64, 88,64, 96,72, 96,88, 88,96, 72,96, 64,88, 64,72, 72,64),
    G('?', 0,15, 15,0, 85,0, 100,15, 100,35, 50,60, 50,74, UP, 50,100),
};
// clang-format on

#define GLYPH_COUNT (sizeof(GLYPHS) / sizeof(GLYPHS[0]))

static const glyph_t *find(char c)
{
    if (c >= 'a' && c <= 'z') {
        c = (char)(c - 'a' + 'A');
    }
    for (size_t i = 0; i < GLYPH_COUNT; i++) {
        if (GLYPHS[i].c == c) {
            return &GLYPHS[i];
        }
    }
    return NULL;
}

bool text_has_glyph(char c)
{
    return c == ' ' || find(c) != NULL;
}

#define MAX_SEGS 32

typedef struct {
    float ax, ay, bx, by;
} seg_t;

/** Segments of a glyph in pixel coordinates (a single point gives a zero-length segment). */
static int glyph_segments(const glyph_t *g, const text_style_t *st, seg_t *out)
{
    // keep the round caps inside the cell
    float r = st->stroke / 2, x0 = r + 0.5f, y0 = r + 0.5f;
    float sx = (st->w - 1 - 2 * r) / 100.0f, sy = (st->h - 1 - 2 * r) / 100.0f;
    int n = 0;
    bool have_prev = false;
    float px = 0, py = 0;
    for (const uint8_t *p = g->p; *p != END && n < MAX_SEGS;) {
        if (*p == UP) {
            have_prev = false;
            p++;
            continue;
        }
        float x = x0 + p[0] * sx, y = y0 + p[1] * sy;
        bool lone = !have_prev && (p[2] == UP || p[2] == END);
        if (have_prev || lone) {
            out[n++] = lone ? (seg_t){x, y, x, y} : (seg_t){px, py, x, y};
        }
        px = x;
        py = y;
        have_prev = true;
        p += 2;
    }
    return n;
}

static float seg_distance(const seg_t *s, float x, float y)
{
    float dx = s->bx - s->ax, dy = s->by - s->ay;
    float len2 = dx * dx + dy * dy;
    float t = len2 > 0 ? ((x - s->ax) * dx + (y - s->ay) * dy) / len2 : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float ex = x - s->ax - t * dx, ey = y - s->ay - t * dy;
    return sqrtf(ex * ex + ey * ey);
}

static uint16_t blend(uint16_t fg, uint16_t bg, float a)
{
    int ia = (int)(a * 256 + 0.5f);
    int r = ((fg >> 11) * ia + (bg >> 11) * (256 - ia) + 128) >> 8;
    int g = (((fg >> 5) & 0x3F) * ia + ((bg >> 5) & 0x3F) * (256 - ia) + 128) >> 8;
    int b = ((fg & 0x1F) * ia + (bg & 0x1F) * (256 - ia) + 128) >> 8;
    return (uint16_t)(r << 11 | g << 5 | b);
}

void text_blend_row(char c, const text_style_t *st, uint16_t cell_y, uint8_t *row, int x0,
                    uint16_t width)
{
    const glyph_t *g = c == ' ' ? NULL : find(c);
    if (c != ' ' && !g) {
        g = find('?');
    }
    if (!g || cell_y >= st->h) {
        return;
    }
    seg_t segs[MAX_SEGS];
    int n = glyph_segments(g, st, segs);
    float r = st->stroke / 2;
    float y = cell_y + 0.5f;
    // segments that can reach this row
    seg_t near[MAX_SEGS];
    int m = 0;
    for (int i = 0; i < n; i++) {
        float lo = fminf(segs[i].ay, segs[i].by) - r - 1,
              hi = fmaxf(segs[i].ay, segs[i].by) + r + 1;
        if (y >= lo && y <= hi) {
            near[m++] = segs[i];
        }
    }
    if (!m) {
        return;
    }
    int from = x0 < 0 ? -x0 : 0;
    int to = x0 + st->w > width ? width - x0 : st->w;
    for (int x = from; x < to; x++) {
        float d = 1e9f;
        for (int i = 0; i < m; i++) {
            float di = seg_distance(&near[i], x + 0.5f, y);
            d = di < d ? di : d;
        }
        float a = r + 0.5f - d; // coverage of a pixel at distance d (1 px wide ramp)
        if (a <= 0) {
            continue;
        }
        uint8_t *px = row + (size_t)(x0 + x) * 2;
        uint16_t col = a >= 1 ? st->fg : blend(st->fg, (uint16_t)(px[0] << 8 | px[1]), a);
        px[0] = col >> 8;
        px[1] = col & 0xFF;
    }
}

void text_render_rows(char c, const text_style_t *st, uint16_t y0, uint16_t rows, uint8_t *out)
{
    for (uint16_t row = 0; row < rows; row++) {
        uint8_t *px = out + (size_t)row * st->w * 2;
        for (uint16_t x = 0; x < st->w; x++) {
            px[2 * x] = st->bg >> 8;
            px[2 * x + 1] = st->bg & 0xFF;
        }
        text_blend_row(c, st, y0 + row, px, 0, st->w);
    }
}
