// SPDX-License-Identifier: GPL-3.0-or-later
// Glyph renderer: decodes .etf rows in batches straight into the display (no frame buffer).

#include "faceview.h"

#include <dirent.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "clock.h"
#include "display.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "etf.h"
#include "face_dot.h"
#include "face_ink.h"
#include "faces.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "text.h"

static const char *TAG = "faceview";

#define BATCH_ROWS 16
#define FILE_BUF   4096 // stdio buffer of the open face (LittleFS reads in big blocks)
#define PATH_MAX_  96

#define CODE_AM 0xE000u // docs/FORMAT_ETF.md
#define CODE_PM 0xE001u

static struct {
    SemaphoreHandle_t lock; // recursive
    uint16_t width, height;
    const char *dir;
    etf_source_t src;
    etf_face_t face;
    etf_file_t fsrc;
    FILE *file; // NULL: embedded face
    bool open;
    char name[FACES_NAME_MAX + 1];
    char want[FACES_NAME_MAX + 1]; // last face asked for; shown as soon as it is installed
    uint8_t shown[BOARD_NUM_DIGITS];
    bool force;
    bool ink_known; // `ink`: colour of the digits of the open face
    uint16_t ink;
    bool dot_known; // `dot`: made from the colon of the open face
    face_dot_t dot;
} s;

static void lock(void)
{
    xSemaphoreTakeRecursive(s.lock, portMAX_DELAY);
}

static void unlock(void)
{
    xSemaphoreGiveRecursive(s.lock);
}

// --- face selection --------------------------------------------------------------------------

static void close_face(void)
{
    s.ink_known = false;
    s.dot_known = false;
    if (s.open) {
        etf_close(&s.face);
        s.open = false;
    }
    if (s.file) {
        fclose(s.file);
        s.file = NULL;
    }
}

static esp_err_t open_fallback(void)
{
    const faces_builtin_t *fb = faces_fallback(s.width, s.height);
    ESP_RETURN_ON_FALSE(fb, ESP_ERR_NOT_FOUND, TAG, "no face for %ux%u", s.width, s.height);
    close_face();
    etf_source_from_memory(&s.src, fb->data, (uint32_t)fb->size);
    ESP_RETURN_ON_ERROR(etf_open(&s.face, &s.src), TAG, "open face");
    s.open = true;
    s.force = true;
    strlcpy(s.name, FACES_BUILTIN_NAME, sizeof(s.name));
    return ESP_OK;
}

static esp_err_t face_path(const char *name, char path[PATH_MAX_])
{
    char file[FACES_NAME_MAX + 20];
    ESP_RETURN_ON_ERROR(faces_file_name(name, s.width, s.height, file, sizeof(file)), TAG, "name");
    snprintf(path, PATH_MAX_, "%s/%s", s.dir ? s.dir : "", file);
    return ESP_OK;
}

static esp_err_t open_file(const char *name)
{
    char path[PATH_MAX_];
    ESP_RETURN_ON_ERROR(face_path(name, path), TAG, "path");
    FILE *f = fopen(path, "rb");
    if (!f) {
        return ESP_ERR_NOT_FOUND;
    }
    close_face();
    setvbuf(f, NULL, _IOFBF, FILE_BUF);
    s.file = f;
    esp_err_t err = etf_source_from_file(&s.src, &s.fsrc, f);
    if (err == ESP_OK) {
        err = etf_open(&s.face, &s.src);
        s.open = err == ESP_OK;
    }
    if (err == ESP_OK && (s.face.canvas_w != s.width || s.face.canvas_h != s.height)) {
        err = ESP_ERR_INVALID_SIZE;
    }
    if (err != ESP_OK) {
        close_face();
        return err;
    }
    s.force = true;
    strlcpy(s.name, name, sizeof(s.name));
    return ESP_OK;
}

esp_err_t faceview_init(uint16_t width, uint16_t height, const char *dir)
{
    if (!s.lock) {
        s.lock = xSemaphoreCreateRecursiveMutex();
        ESP_RETURN_ON_FALSE(s.lock, ESP_ERR_NO_MEM, TAG, "mutex");
    }
    lock();
    s.width = width;
    s.height = height;
    s.dir = dir;
    esp_err_t err = open_fallback();
    unlock();
    return err;
}

esp_err_t faceview_load(const char *name)
{
    ESP_RETURN_ON_FALSE(s.lock && name, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    lock();
    strlcpy(s.want, name, sizeof(s.want));
    esp_err_t err;
    if (strcmp(name, FACES_BUILTIN_NAME) == 0) {
        err = open_fallback();
    } else {
        err = open_file(name);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "face '%s': %s - using '%s'", name, esp_err_to_name(err),
                     FACES_BUILTIN_NAME);
            open_fallback();
        }
    }
    ESP_LOGI(TAG, "face '%s' %ux%u", s.name, s.width, s.height);
    unlock();
    return err;
}

/** Structure, panel size and glyph checksums of a face file. */
static esp_err_t check_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    ESP_RETURN_ON_FALSE(f, ESP_ERR_NOT_FOUND, TAG, "open");
    setvbuf(f, NULL, _IOFBF, FILE_BUF);
    etf_source_t src;
    etf_file_t file;
    etf_face_t face;
    esp_err_t err = etf_source_from_file(&src, &file, f);
    if (err == ESP_OK) {
        err = etf_open(&face, &src);
    }
    if (err == ESP_OK) {
        if (face.canvas_w != s.width || face.canvas_h != s.height) {
            err = ESP_ERR_INVALID_SIZE;
        }
        for (uint16_t i = 0; err == ESP_OK && i < face.glyph_count; i++) {
            err = etf_verify_glyph(&face, &face.glyphs[i]);
        }
        etf_close(&face);
    }
    fclose(f);
    return err;
}

/** Lock held: the active face must not keep its file open while that file changes. */
static bool release_if_active(const char *name)
{
    bool active = s.file && strcmp(s.name, name) == 0;
    if (active) {
        open_fallback();
    }
    return active;
}

esp_err_t faceview_install(const char *tmp_path, const char *name)
{
    ESP_RETURN_ON_FALSE(s.lock, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    char path[PATH_MAX_];
    esp_err_t err =
        strcmp(name, FACES_BUILTIN_NAME) == 0 ? ESP_ERR_INVALID_ARG : face_path(name, path);
    if (err == ESP_OK) {
        err = check_file(tmp_path);
    }
    if (err == ESP_OK) {
        lock();
        // also the face the settings ask for while it was missing (empty or formatted storage)
        bool active = release_if_active(name) || (!s.file && strcmp(s.want, name) == 0);
        err = rename(tmp_path, path) == 0 ? ESP_OK : ESP_FAIL;
        if (active) {
            faceview_load(name);
        }
        unlock();
    }
    if (err != ESP_OK) {
        unlink(tmp_path);
    }
    return err;
}

esp_err_t faceview_remove(const char *name)
{
    ESP_RETURN_ON_FALSE(s.lock, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    char path[PATH_MAX_];
    ESP_RETURN_ON_ERROR(face_path(name, path), TAG, "path");
    lock();
    release_if_active(name);
    esp_err_t err = unlink(path) == 0 ? ESP_OK : ESP_ERR_NOT_FOUND;
    unlock();
    return err;
}

esp_err_t faceview_with_files_closed(esp_err_t (*op)(void))
{
    ESP_RETURN_ON_FALSE(s.lock && op, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    lock();
    char name[FACES_NAME_MAX + 1];
    strlcpy(name, s.name, sizeof(name));
    bool was_file = s.file != NULL;
    if (was_file) {
        open_fallback();
    }
    esp_err_t err = op();
    if (was_file) {
        faceview_load(name);
    }
    unlock();
    return err;
}

void faceview_list(void (*cb)(const char *name, void *ctx), void *ctx)
{
    cb(FACES_BUILTIN_NAME, ctx);
    DIR *d = s.dir ? opendir(s.dir) : NULL;
    if (!d) {
        return;
    }
    struct dirent *e;
    char name[FACES_NAME_MAX + 1];
    while ((e = readdir(d)) != NULL) {
        if (faces_parse_file_name(e->d_name, s.width, s.height, name) &&
            strcmp(name, FACES_BUILTIN_NAME) != 0) {
            cb(name, ctx);
        }
    }
    closedir(d);
}

void faceview_face_name(char *out, size_t size)
{
    if (!s.lock) {
        strlcpy(out, "", size);
        return;
    }
    lock();
    strlcpy(out, s.open ? s.name : "", size);
    unlock();
}

void faceview_invalidate(void)
{
    s.force = true;
}

// --- drawing ---------------------------------------------------------------------------------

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

static const etf_glyph_t *find_glyph(uint32_t code)
{
    const etf_glyph_t *g = etf_find(&s.face, code);
    return g ? g : etf_find(&s.face, ETF_CODE_BLANK);
}

/**
 * Decode a glyph and send it to `digits` (0: decode only, for measurements). Two row buffers:
 * the next rows are decoded while the DMA still sends the previous ones.
 */
static esp_err_t render(const etf_glyph_t *g, uint8_t digits)
{
    size_t work_size = etf_dec_work_size(g);
    size_t batch = (size_t)g->w * 2 * BATCH_ROWS;
    void *work = malloc(work_size);
    uint8_t *rows[2] = {heap_caps_malloc(batch, MALLOC_CAP_DMA),
                        heap_caps_malloc(batch, MALLOC_CAP_DMA)};
    esp_err_t err = (work && rows[0] && rows[1]) ? ESP_OK : ESP_ERR_NO_MEM;
    bool area = false;
    etf_dec_t dec;
    if (err == ESP_OK) {
        err = etf_dec_begin(&dec, &s.face, g, work, work_size);
    }
    if (err == ESP_OK && digits) {
        err = display_area_begin(digits, g->x, g->y, g->w, g->h);
        area = err == ESP_OK;
    }
    int cur = 0;
    for (uint16_t y = 0; err == ESP_OK && y < g->h; cur ^= 1) {
        uint16_t n = 0;
        while (err == ESP_OK && n < BATCH_ROWS && y + n < g->h) {
            err = etf_dec_row(&dec, rows[cur] + (size_t)n * g->w * 2);
            n++;
        }
        if (err == ESP_OK && digits) {
            // waits for the transfer before, so rows[cur ^ 1] is free for the next batch
            err = display_area_write_async(rows[cur], (size_t)n * g->w * 2);
        }
        y += n;
    }
    if (area) {
        esp_err_t end = display_area_end(); // waits for the last transfer
        err = err == ESP_OK ? end : err;
    }
    heap_caps_free(rows[0]);
    heap_caps_free(rows[1]);
    free(work);
    return err;
}

/** Text for signs a face may have no glyph for, NULL for other codes. */
static const char *sign_text(uint32_t code)
{
    switch (code) {
        case ETF_CODE_COLON:
            return ":";
        case CODE_AM:
            return "AM";
        case CODE_PM:
            return "PM";
        default:
            return NULL;
    }
}

/** Colour of the digits of the open face, from its '8'. */
static esp_err_t find_ink(void)
{
    const etf_glyph_t *g = etf_find(&s.face, '8');
    ESP_RETURN_ON_FALSE(g, ESP_ERR_NOT_FOUND, TAG, "no 8");
    size_t work_size = etf_dec_work_size(g);
    void *work = malloc(work_size);
    uint8_t *row = malloc((size_t)g->w * 2);
    face_ink_t *ink = calloc(1, sizeof(*ink));
    etf_dec_t dec;
    esp_err_t err =
        work && row && ink ? etf_dec_begin(&dec, &s.face, g, work, work_size) : ESP_ERR_NO_MEM;
    if (err == ESP_OK) { // the area around a cropped glyph is background
        const uint8_t bg[2] = {(uint8_t)(g->bg_color >> 8), (uint8_t)g->bg_color};
        if (g->w < s.face.canvas_w || g->h < s.face.canvas_h) {
            face_ink_add(ink, bg, 1);
        }
    }
    for (uint16_t y = 0; err == ESP_OK && y < g->h; y++) {
        err = etf_dec_row(&dec, row);
        if (err == ESP_OK) {
            face_ink_add(ink, row, g->w);
        }
    }
    if (err == ESP_OK) {
        s.ink = face_ink_color(ink);
        s.ink_known = true;
    }
    free(ink);
    free(row);
    free(work);
    return err;
}

typedef enum { DOT_FIND, DOT_COLON, DOT_BLANK } dot_step_t;

/** Pass every row of a glyph (full canvas) to one step of measuring the dot. */
static esp_err_t measure_dot(const etf_glyph_t *g, dot_step_t step, face_dot_work_t *dw)
{
    uint16_t cw = s.face.canvas_w, ch = s.face.canvas_h;
    size_t work_size = etf_dec_work_size(g);
    void *work = malloc(work_size);
    uint8_t *row = malloc((size_t)cw * 2);
    etf_dec_t dec;
    esp_err_t err = work && row ? etf_dec_begin(&dec, &s.face, g, work, work_size) : ESP_ERR_NO_MEM;
    for (uint16_t y = 0; err == ESP_OK && y < ch; y++) {
        for (uint16_t x = 0; x < cw; x++) {
            row[2 * x] = (uint8_t)(g->bg_color >> 8);
            row[2 * x + 1] = (uint8_t)g->bg_color;
        }
        if (y >= g->y && y < g->y + g->h) {
            err = etf_dec_row(&dec, row + (size_t)g->x * 2);
        }
        if (err != ESP_OK) {
            break;
        }
        if (step == DOT_FIND) {
            face_dot_find_row(dw, cw, ch, y, row);
        } else {
            face_dot_measure_row(dw, &s.dot, y, row, step == DOT_BLANK);
        }
    }
    free(row);
    free(work);
    return err;
}

/** The dot of the date, from the colon of the open face; a flat one if it has none. */
static esp_err_t find_dot(void)
{
    const etf_glyph_t *colon = etf_find(&s.face, ETF_CODE_COLON);
    const etf_glyph_t *blank = etf_find(&s.face, ETF_CODE_BLANK);
    bool found = false;
    esp_err_t err = ESP_OK;
    if (colon) {
        face_dot_work_t *dw = calloc(1, sizeof(*dw));
        ESP_RETURN_ON_FALSE(dw, ESP_ERR_NO_MEM, TAG, "dot");
        err = measure_dot(colon, DOT_FIND, dw);
        found = err == ESP_OK && face_dot_found(dw, s.face.canvas_w, s.face.canvas_h, &s.dot);
        if (found) {
            err = measure_dot(colon, DOT_COLON, dw);
            if (err == ESP_OK && blank) {
                err = measure_dot(blank, DOT_BLANK, dw);
            }
            face_dot_finish(dw, &s.dot);
        }
        free(dw);
    }
    if (err == ESP_OK && !found) {
        face_dot_plain(&s.dot, s.face.canvas_w, s.face.canvas_h, s.ink);
    }
    const etf_glyph_t *digit = etf_find(&s.face, '8'); // tells where the digits stand
    if (err == ESP_OK && digit) {
        face_dot_work_t *dw = calloc(1, sizeof(*dw));
        ESP_RETURN_ON_FALSE(dw, ESP_ERR_NO_MEM, TAG, "dot");
        err = measure_dot(digit, DOT_FIND, dw);
        if (err == ESP_OK) {
            face_dot_place(&s.dot, dw);
        }
        free(dw);
    }
    s.dot_known = err == ESP_OK;
    return err;
}

/**
 * Draw over the glyph `base` of the face (missing: black): `text` in the colour of the digits, or
 * the dot of the date (NULL).
 */
static esp_err_t render_over(uint32_t base, const char *text, uint8_t digits)
{
    if (!s.ink_known) {
        ESP_RETURN_ON_ERROR(find_ink(), TAG, "colour of the digits");
    }
    if (!text && !s.dot_known) {
        ESP_RETURN_ON_ERROR(find_dot(), TAG, "dot");
    }
    uint16_t cw = s.face.canvas_w, ch = s.face.canvas_h;
    size_t len = text ? strlen(text) : 0;
    // the colon as high as a digit, AM / PM so that it leaves a margin
    uint16_t h = ch / 2;
    while (len > 1 && h > 8 && text_width(h, len) > cw * 2 / 3) {
        h--;
    }
    const text_style_t style = {
        .w = text_cell_w(h), .h = h, .stroke = len > 1 ? h / 8.0f : cw / 7.0f, .fg = s.ink};
    int tx = len ? (cw - text_width(h, len)) / 2 : 0, ty = (ch - h) / 2;

    const etf_glyph_t *g = etf_find(&s.face, base);
    uint16_t bg = g ? g->bg_color : 0x0000;
    size_t work_size = g ? etf_dec_work_size(g) : 1;
    size_t line = (size_t)cw * 2;
    void *work = malloc(work_size);
    uint8_t *rows = heap_caps_malloc(line * BATCH_ROWS, MALLOC_CAP_DMA);
    esp_err_t err = work && rows ? ESP_OK : ESP_ERR_NO_MEM;
    etf_dec_t dec;
    if (err == ESP_OK && g) {
        err = etf_dec_begin(&dec, &s.face, g, work, work_size);
    }
    bool area = false;
    if (err == ESP_OK) {
        err = display_area_begin(digits, 0, 0, cw, ch);
        area = err == ESP_OK;
    }
    for (uint16_t y = 0; err == ESP_OK && y < ch;) {
        uint16_t n = 0;
        for (; err == ESP_OK && n < BATCH_ROWS && y + n < ch; n++) {
            uint8_t *row = rows + n * line;
            int at = y + n;
            for (uint16_t x = 0; x < cw; x++) {
                row[2 * x] = (uint8_t)(bg >> 8);
                row[2 * x + 1] = (uint8_t)bg;
            }
            if (g && at >= g->y && at < g->y + g->h) {
                err = etf_dec_row(&dec, row + (size_t)g->x * 2);
            }
            for (size_t i = 0; at >= ty && at < ty + h && i < len; i++) {
                text_blend_row(text[i], &style, (uint16_t)(at - ty), row,
                               tx + (int)i * text_advance(h), cw);
            }
            if (!text && err == ESP_OK) {
                face_dot_draw_row(&s.dot, (uint16_t)at, row);
            }
        }
        if (err == ESP_OK) {
            err = display_area_write(rows, n * line);
        }
        y += n;
    }
    if (area) {
        esp_err_t end = display_area_end();
        err = err == ESP_OK ? end : err;
    }
    heap_caps_free(rows);
    free(work);
    return err;
}

esp_err_t faceview_draw(uint8_t digits, uint32_t code)
{
    ESP_RETURN_ON_FALSE(s.lock, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    lock();
    esp_err_t err = ESP_ERR_INVALID_STATE;
    if (s.open && sign_text(code) && !etf_find(&s.face, code)) {
        err = render_over(ETF_CODE_BLANK, sign_text(code), digits);
    } else if (s.open) {
        const etf_glyph_t *g = find_glyph(code);
        if (g) {
            err = render(g, digits);
            if (err == ESP_OK) {
                err = fill_around(digits, g);
            }
        } else { // face without blank glyph: plain black
            err = display_fill(digits, 0, 0, s.face.canvas_w, s.face.canvas_h, 0x0000);
        }
    }
    unlock();
    return err;
}

/** Draw a digit with the dot of the date. */
static esp_err_t draw_with_dot(uint8_t digits, uint32_t code)
{
    lock();
    esp_err_t err = s.open ? render_over(code, NULL, digits) : ESP_ERR_INVALID_STATE;
    unlock();
    return err;
}

/** Glyph code for a digit value of the clock logic. */
static uint32_t value_code(uint8_t value)
{
    switch (value) {
        case CLOCK_BLANK:
            return ETF_CODE_BLANK;
        case CLOCK_COLON:
            return ETF_CODE_COLON;
        case CLOCK_AM:
            return CODE_AM;
        case CLOCK_PM:
            return CODE_PM;
        default:
            return '0' + value;
    }
}

esp_err_t faceview_show(const uint8_t values[BOARD_NUM_DIGITS])
{
    ESP_RETURN_ON_FALSE(s.lock, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    lock();
    uint8_t mask = clock_changed(s.shown, values, s.force);
    s.force = false; // before drawing: an invalidate during the drawing must not get lost
    esp_err_t err = ESP_OK;
    int first = 0; // the colon first: new digits must not delay its blinking
    for (int d = 0; d < BOARD_NUM_DIGITS; d++) {
        if (values[d] == CLOCK_COLON || s.shown[d] == CLOCK_COLON) {
            first = d;
        }
    }
    for (int i = 0; i < BOARD_NUM_DIGITS && err == ESP_OK; i++) {
        int d = i == 0 ? first : i <= first ? i - 1 : i;
        if (!(mask & (1u << d))) {
            continue;
        }
        uint8_t v = values[d];
        if ((v & ~CLOCK_WITH_DOT) <= 9 && v & CLOCK_WITH_DOT) {
            err = draw_with_dot((uint8_t)(1u << d), '0' + (uint32_t)(v & ~CLOCK_WITH_DOT));
        } else {
            err = faceview_draw((uint8_t)(1u << d), value_code(v));
        }
        s.shown[d] = values[d];
    }
    if (err != ESP_OK) {
        s.force = true; // retry everything next time
        if (s.file && err != ESP_ERR_NO_MEM && err != ESP_ERR_TIMEOUT) {
            ESP_LOGE(TAG, "face '%s' is damaged (%s) - using '%s'", s.name, esp_err_to_name(err),
                     FACES_BUILTIN_NAME);
            open_fallback();
        }
    }
    unlock();
    return err;
}

// --- diagnostics -----------------------------------------------------------------------------

esp_err_t faceview_benchmark(void)
{
    static const char *const ENC[] = {"RAW565", "RLE565", "RLE_PAL8", "DEFLATE565", "DEFLATE_PAL8"};
    ESP_RETURN_ON_FALSE(s.lock, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    lock();
    esp_err_t err = s.open ? ESP_OK : ESP_ERR_INVALID_STATE;
    printf("face '%s' (%s)\n", s.name, s.file ? "storage" : "embedded");
    int64_t sum_dec = 0, sum_draw = 0, max_draw = 0;
    int n = 0;
    for (uint32_t c = '0'; err == ESP_OK && c <= '9'; c++) {
        const etf_glyph_t *g = etf_find(&s.face, c);
        if (!g) {
            continue;
        }
        int64_t t0 = esp_timer_get_time();
        err = render(g, 0);
        int64_t t1 = esp_timer_get_time();
        if (err == ESP_OK) {
            err = faceview_draw(DISPLAY_DIGIT(0), c);
        }
        int64_t t2 = esp_timer_get_time();
        printf("  '%c' %3ux%-3u %-12s %6" PRIu32
               " bytes  work %5u  decode %6lld us  draw %6lld us\n",
               (char)c, g->w, g->h, g->encoding < 5 ? ENC[g->encoding] : "?", g->data_size,
               (unsigned)etf_dec_work_size(g), t1 - t0, t2 - t1);
        sum_dec += t1 - t0;
        sum_draw += t2 - t1;
        max_draw = t2 - t1 > max_draw ? t2 - t1 : max_draw;
        n++;
    }
    if (n && err == ESP_OK) {
        int64_t t0 = esp_timer_get_time();
        err = faceview_draw(DISPLAY_ALL_DIGITS, '8');
        int64_t all = esp_timer_get_time() - t0;
        t0 = esp_timer_get_time();
        for (int d = 0; d < BOARD_NUM_DIGITS && err == ESP_OK; d++) {
            err = faceview_draw(DISPLAY_DIGIT(d), '0' + d);
        }
        int64_t six = esp_timer_get_time() - t0;
        // a blinking colon: both should take about the same time
        t0 = esp_timer_get_time();
        err = err == ESP_OK ? faceview_draw(DISPLAY_DIGIT(0), ETF_CODE_COLON) : err;
        int64_t colon = esp_timer_get_time() - t0;
        t0 = esp_timer_get_time();
        err = err == ESP_OK ? faceview_draw(DISPLAY_DIGIT(0), ETF_CODE_BLANK) : err;
        int64_t blank = esp_timer_get_time() - t0;
        printf("  colon (%s) %lld us, blank %lld us\n",
               etf_find(&s.face, ETF_CODE_COLON) ? "in the face" : "drawn", colon, blank);
        printf("  mean decode %lld us, mean draw %lld us, max draw %lld us\n", sum_dec / n,
               sum_draw / n, max_draw);
        printf("  same glyph on all digits %lld us, six different digits %lld us\n", all, six);
    }
    printf("  heap free %u, largest block %u bytes\n",
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    s.force = true;
    unlock();
    return err;
}

// Expected on a clock with the usual digit order, left to right:
//   colours: white, yellow, blue, green, red, magenta  -  numbers: 5 4 3 2 1 0
esp_err_t faceview_test(void)
{
    static const uint16_t COLORS[BOARD_NUM_DIGITS] = {0xF81F, 0xF800, 0x07E0,
                                                      0x001F, 0xFFE0, 0xFFFF};
    ESP_RETURN_ON_FALSE(s.lock, ESP_ERR_INVALID_STATE, TAG, "not initialised");
    lock();
    esp_err_t err = ESP_OK;
    for (int d = 0; d < BOARD_NUM_DIGITS && err == ESP_OK; d++) {
        err = display_fill(DISPLAY_DIGIT(d), 0, 0, s.width, s.height, COLORS[d]);
    }
    vTaskDelay(pdMS_TO_TICKS(3000));
    for (int d = 0; d < BOARD_NUM_DIGITS && err == ESP_OK; d++) {
        err = faceview_draw(DISPLAY_DIGIT(d), '0' + d);
    }
    vTaskDelay(pdMS_TO_TICKS(2000));
    s.force = true;
    unlock();
    return err;
}
