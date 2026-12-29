// SPDX-License-Identifier: GPL-3.0-or-later
// Scenes on the panels, see text.h.

#include <string.h>

#include "display.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "text.h"

static const char *TAG = "text";

#define BATCH_ROWS 16

static struct {
    bool valid[TEXT_PANELS];
    text_scene_t shown[TEXT_PANELS];
} s;

void text_invalidate(void)
{
    memset(s.valid, 0, sizeof(s.valid));
}

static esp_err_t draw_rows(int col, const text_scene_t *sc, uint16_t y0, uint16_t y1)
{
    uint16_t w = display_width();
    uint8_t digit = DISPLAY_DIGIT(TEXT_PANELS - 1 - col); // column 0 = leftmost = hours tens
    size_t batch = (size_t)w * 2 * BATCH_ROWS;
    uint8_t *rows[2] = {heap_caps_malloc(batch, MALLOC_CAP_DMA),
                        heap_caps_malloc(batch, MALLOC_CAP_DMA)};
    esp_err_t err = rows[0] && rows[1] ? ESP_OK : ESP_ERR_NO_MEM;
    bool area = false;
    if (err == ESP_OK) {
        err = display_area_begin(digit, 0, y0, w, y1 - y0);
        area = err == ESP_OK;
    }
    int cur = 0;
    for (uint16_t y = y0; err == ESP_OK && y < y1; y += BATCH_ROWS, cur ^= 1) {
        uint16_t n = y1 - y < BATCH_ROWS ? y1 - y : BATCH_ROWS;
        text_scene_render_rows(sc, w, y, n, rows[cur]);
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

esp_err_t text_scene_show(int col, const text_scene_t *sc)
{
    ESP_RETURN_ON_FALSE(sc && col >= 0 && col < TEXT_PANELS, ESP_ERR_INVALID_ARG, TAG, "args");
    uint16_t h = display_height();
    text_scene_t scaled = *sc; // laid out for the large panels
    text_scene_scale(&scaled, TEXT_LAYOUT_W, TEXT_LAYOUT_H, display_width(), h);
    uint16_t y0 = 0, y1 = h;
    if (s.valid[col] && !text_scene_diff(&s.shown[col], &scaled, h, &y0, &y1)) {
        return ESP_OK;
    }
    s.valid[col] = false;
    ESP_RETURN_ON_ERROR(draw_rows(col, &scaled, y0, y1), TAG, "panel %d", col);
    s.shown[col] = scaled;
    s.valid[col] = true;
    return ESP_OK;
}
