// SPDX-License-Identifier: GPL-3.0-or-later
// Draws clock-face glyphs on the digit displays (decode .etf rows straight to the panels).
// All functions may be called from any task.

#pragma once

#include <stddef.h>
#include <stdint.h>

#include "board.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Start with the embedded fallback face for the panel size; storage faces come from `dir`. */
esp_err_t faceview_init(uint16_t width, uint16_t height, const char *dir);

/**
 * Switch to the face `name` (file <dir>/<name>_<W>x<H>.etf; the embedded one needs no file).
 * If it cannot be opened the fallback is shown and the error returned.
 */
esp_err_t faceview_load(const char *name);

/** Call `cb` for every available face of this panel size (embedded one first). */
void faceview_list(void (*cb)(const char *name, void *ctx), void *ctx);

/**
 * Check the uploaded file `tmp_path` (same file system as the faces) and make it the face `name`,
 * replacing an existing one. A rejected file is deleted. The new face is shown if it is the active
 * one or the one last asked for with faceview_load() that was missing until now.
 */
esp_err_t faceview_install(const char *tmp_path, const char *name);

/** Delete a face; if it is the active one the fallback is shown. */
esp_err_t faceview_remove(const char *name);

/**
 * Run `op` (e.g. formatting the storage) while no face file is open: a stored active face is
 * swapped for the embedded one and loaded again afterwards (the embedded one stays if it is gone).
 * Drawing waits meanwhile. Returns the result of `op`.
 */
esp_err_t faceview_with_files_closed(esp_err_t (*op)(void));

/**
 * Draw one glyph (Unicode code, e.g. '7' or ETF_CODE_BLANK) on the selected digits. Colon, AM and
 * PM are drawn in the colour of the digits if the face has no glyph for them.
 */
esp_err_t faceview_draw(uint8_t digits, uint32_t code);

/** Show six digit values (also CLOCK_BLANK, _COLON, _AM, _PM); redraws only changed digits. */
esp_err_t faceview_show(const uint8_t values[BOARD_NUM_DIGITS]);

/** Force a full redraw with the next faceview_show() (face change, panels powered on). */
void faceview_invalidate(void);

/** Copy the name of the active face, "" if none. */
void faceview_face_name(char *out, size_t size);

/** Measure decode and draw times of the digits of the active face, print them (P2.6). */
esp_err_t faceview_benchmark(void);

/** Bring-up test: a colour per digit, then the digit index per digit (takes a few seconds). */
esp_err_t faceview_test(void);

#ifdef __cplusplus
}
#endif
