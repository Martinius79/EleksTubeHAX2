// SPDX-License-Identifier: GPL-3.0-or-later
// Draws clock-face glyphs on the digit displays (decode .etf rows straight to the panels).

#pragma once

#include <stdint.h>

#include "board.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Open the face for the panel size (for now the embedded fallback; storage faces in P4.8). */
esp_err_t faceview_init(uint16_t width, uint16_t height);

/** Draw one glyph (Unicode code, e.g. '7' or ETF_CODE_BLANK) on the selected digits. */
esp_err_t faceview_draw(uint8_t digits, uint32_t code);

/** Show six digit values (CLOCK_BLANK for an empty digit); redraws only changed digits. */
esp_err_t faceview_show(const uint8_t values[BOARD_NUM_DIGITS]);

/** Force a full redraw with the next faceview_show() (face change, panels powered on). */
void faceview_invalidate(void);

/** Name of the active face (metadata), "" if none. */
const char *faceview_face_name(void);

#ifdef __cplusplus
}
#endif
