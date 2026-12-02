// SPDX-License-Identifier: GPL-3.0-or-later
// Two text rows across the six panels, see text.h.

#include <stdlib.h>
#include <string.h>

#include "display.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "text.h"

static const char *TAG = "text";

#define BATCH_ROWS 16

static struct {
    bool valid[TEXT_COLS];
    char top[TEXT_COLS], bottom[TEXT_COLS];
    uint16_t top_color, bottom_color;
} s;

void text_invalidate(void)
{
    memset(s.valid, 0, sizeof(s.valid));
}

/** Cell layout of a panel: two characters stacked, centred. */
static void layout(uint16_t w, uint16_t h, text_style_t *st, uint16_t *x, uint16_t *y_top,
                   uint16_t *y_bottom)
{
    st->w = (uint16_t)(w * 0.62f);
    st->h = (uint16_t)(h * 0.36f);
    st->stroke = w * 0.075f;
    *x = (w - st->w) / 2;
    uint16_t gap = (uint16_t)(h * 0.08f);
    *y_top = (h - 2 * st->h - gap) / 2;
    *y_bottom = *y_top + st->h + gap;
}

static esp_err_t draw_panel(int col, char top, char bottom, uint16_t top_color,
                            uint16_t bottom_color)
{
    uint16_t w = display_width(), h = display_height();
    text_style_t st = {.bg = 0x0000};
    uint16_t cx, ty, by;
    layout(w, h, &st, &cx, &ty, &by);
    uint8_t digit = DISPLAY_DIGIT(TEXT_COLS - 1 - col); // column 0 = leftmost = hours tens
    size_t batch = (size_t)w * 2 * BATCH_ROWS;
    uint8_t *rows[2] = {heap_caps_malloc(batch, MALLOC_CAP_DMA),
                        heap_caps_malloc(batch, MALLOC_CAP_DMA)};
    esp_err_t err = rows[0] && rows[1] ? ESP_OK : ESP_ERR_NO_MEM;
    bool area = false;
    if (err == ESP_OK) {
        err = display_area_begin(digit, 0, 0, w, h);
        area = err == ESP_OK;
    }
    int cur = 0;
    for (uint16_t y = 0; err == ESP_OK && y < h; y += BATCH_ROWS, cur ^= 1) {
        uint16_t n = h - y < BATCH_ROWS ? h - y : BATCH_ROWS;
        memset(rows[cur], 0, (size_t)w * 2 * n); // black background
        for (uint16_t r = 0; r < n; r++) {
            uint16_t yy = y + r;
            char c = 0;
            uint16_t cell_y = 0;
            if (yy >= ty && yy < ty + st.h) {
                c = top;
                cell_y = yy - ty;
                st.fg = top_color;
            } else if (yy >= by && yy < by + st.h) {
                c = bottom;
                cell_y = yy - by;
                st.fg = bottom_color;
            }
            if (c && c != ' ') {
                text_render_rows(c, &st, cell_y, 1, rows[cur] + ((size_t)r * w + cx) * 2);
            }
        }
        err = display_area_write_async(rows[cur], (size_t)w * 2 * n);
    }
    if (area) {
        esp_err_t end = display_area_end();
        err = err == ESP_OK ? end : err;
    }
    heap_caps_free(rows[0]);
    heap_caps_free(rows[1]);
    return err;
}

esp_err_t text_show(const text_screen_t *scr)
{
    ESP_RETURN_ON_FALSE(scr, ESP_ERR_INVALID_ARG, TAG, "screen");
    bool colors = scr->top_color != s.top_color || scr->bottom_color != s.bottom_color;
    s.top_color = scr->top_color;
    s.bottom_color = scr->bottom_color;
    size_t lt = strlen(scr->top), lb = strlen(scr->bottom);
    for (int col = 0; col < TEXT_COLS; col++) {
        char t = col < (int)lt ? scr->top[col] : ' ';
        char b = col < (int)lb ? scr->bottom[col] : ' ';
        if (s.valid[col] && !colors && s.top[col] == t && s.bottom[col] == b) {
            continue;
        }
        s.valid[col] = false;
        ESP_RETURN_ON_ERROR(draw_panel(col, t, b, scr->top_color, scr->bottom_color), TAG,
                            "panel %d", col);
        s.top[col] = t;
        s.bottom[col] = b;
        s.valid[col] = true;
    }
    return ESP_OK;
}
