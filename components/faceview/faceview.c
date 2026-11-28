// SPDX-License-Identifier: GPL-3.0-or-later
// Glyph renderer: decodes .etf rows in batches straight into the display (no frame buffer).

#include "faceview.h"

#include <stdlib.h>
#include <string.h>

#include "clock.h"
#include "display.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "etf.h"
#include "faces.h"

static const char *TAG = "faceview";

#define BATCH_ROWS 16

static struct {
    etf_source_t src;
    etf_face_t face;
    bool open;
    char name[32];
    uint8_t shown[BOARD_NUM_DIGITS];
    bool force;
} s;

esp_err_t faceview_init(uint16_t width, uint16_t height)
{
    const faces_builtin_t *fb = faces_fallback(width, height);
    ESP_RETURN_ON_FALSE(fb, ESP_ERR_NOT_FOUND, TAG, "no face for %ux%u", width, height);
    if (s.open) {
        etf_close(&s.face);
        s.open = false;
    }
    etf_source_from_memory(&s.src, fb->data, (uint32_t)fb->size);
    ESP_RETURN_ON_ERROR(etf_open(&s.face, &s.src), TAG, "open face");
    s.open = true;
    if (etf_meta_get(&s.face, "name", s.name, sizeof(s.name)) != ESP_OK) {
        strcpy(s.name, "?");
    }
    s.force = true;
    ESP_LOGI(TAG, "face '%s' %ux%u", s.name, width, height);
    return ESP_OK;
}

const char *faceview_face_name(void)
{
    return s.open ? s.name : "";
}

void faceview_invalidate(void)
{
    s.force = true;
}

/** Fill the canvas area around the glyph rectangle (no full-screen clear: no flicker). */
static esp_err_t fill_around(uint8_t digits, const etf_glyph_t *g)
{
    uint16_t cw = s.face.canvas_w, ch = s.face.canvas_h;
    esp_err_t err = ESP_OK;
    if (g->y > 0) {
        err = display_fill(digits, 0, 0, cw, g->y, g->bg_color);
    }
    if (err == ESP_OK && g->y + g->h < ch) {
        err = display_fill(digits, 0, g->y + g->h, cw, ch - g->y - g->h, g->bg_color);
    }
    if (err == ESP_OK && g->x > 0) {
        err = display_fill(digits, 0, g->y, g->x, g->h, g->bg_color);
    }
    if (err == ESP_OK && g->x + g->w < cw) {
        err = display_fill(digits, g->x + g->w, g->y, cw - g->x - g->w, g->h, g->bg_color);
    }
    return err;
}

esp_err_t faceview_draw(uint8_t digits, uint32_t code)
{
    ESP_RETURN_ON_FALSE(s.open, ESP_ERR_INVALID_STATE, TAG, "no face");
    const etf_glyph_t *g = etf_find(&s.face, code);
    if (!g) {
        g = etf_find(&s.face, ETF_CODE_BLANK);
    }
    if (!g) { // face without blank glyph: plain black
        return display_fill(digits, 0, 0, s.face.canvas_w, s.face.canvas_h, 0x0000);
    }
    size_t work_size = etf_dec_work_size(g);
    void *work = malloc(work_size);
    uint8_t *rows = heap_caps_malloc((size_t)g->w * 2 * BATCH_ROWS, MALLOC_CAP_DMA);
    esp_err_t err = (work && rows) ? ESP_OK : ESP_ERR_NO_MEM;
    etf_dec_t dec;
    if (err == ESP_OK) {
        err = etf_dec_begin(&dec, &s.face, g, work, work_size);
    }
    if (err == ESP_OK) {
        err = display_area_begin(digits, g->x, g->y, g->w, g->h);
    }
    for (uint16_t y = 0; err == ESP_OK && y < g->h;) {
        uint16_t n = 0;
        while (err == ESP_OK && n < BATCH_ROWS && y + n < g->h) {
            err = etf_dec_row(&dec, rows + (size_t)n * g->w * 2);
            n++;
        }
        if (err == ESP_OK) {
            err = display_area_write(rows, (size_t)n * g->w * 2);
        }
        y += n;
    }
    if (err != ESP_ERR_NO_MEM) {
        display_area_end();
    }
    heap_caps_free(rows);
    free(work);
    if (err == ESP_OK) {
        err = fill_around(digits, g);
    }
    return err;
}

esp_err_t faceview_show(const uint8_t values[BOARD_NUM_DIGITS])
{
    uint8_t mask = clock_changed(s.shown, values, s.force);
    for (int d = 0; d < BOARD_NUM_DIGITS; d++) {
        if (!(mask & (1u << d))) {
            continue;
        }
        uint32_t code = values[d] == CLOCK_BLANK ? ETF_CODE_BLANK : '0' + values[d];
        esp_err_t err = faceview_draw((uint8_t)(1u << d), code);
        if (err != ESP_OK) {
            s.force = true; // retry everything next time
            return err;
        }
        s.shown[d] = values[d];
    }
    s.force = false;
    return ESP_OK;
}
