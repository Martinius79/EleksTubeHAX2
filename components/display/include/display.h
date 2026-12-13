// SPDX-License-Identifier: GPL-3.0-or-later
// The six digit displays: SPI transport, chip select and panel init for the active board.
//
// Drawing targets a set of digits (bit mask, bit n = digit n, see board.h for the index
// convention); all selected panels receive the same pixels. Pixels are RGB565 big-endian,
// exactly what the ETF decoder produces.
//
//   display_area_begin(DISPLAY_DIGIT(3), x, y, w, h);
//   for each row: display_area_write(row, w * 2);
//   display_area_end();

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "board.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DISPLAY_DIGIT(n)   ((uint8_t)(1u << (n)))
#define DISPLAY_ALL_DIGITS ((uint8_t)((1u << BOARD_NUM_DIGITS) - 1))

/**
 * Bring up SPI, chip select and all panels of the board. The panels hold a black image and stay
 * dark until display_set_brightness() is called.
 */
esp_err_t display_init(const board_profile_t *board);

/** Visible size of one panel (portrait). 0 before display_init(). */
uint16_t display_width(void);
uint16_t display_height(void);

/** Fill an area of the selected digits with one colour (RGB565 value). */
esp_err_t display_fill(uint8_t digits, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                       uint16_t color);

/** Start writing w*h pixels to an area of the selected digits. */
esp_err_t display_area_begin(uint8_t digits, uint16_t x, uint16_t y, uint16_t w, uint16_t h);

/**
 * Append pixel bytes (any multiple of 2, any number of calls). Blocks until sent. `data` must be
 * DMA capable and is modified in place when the brightness is reduced in software.
 */
esp_err_t display_area_write(uint8_t *data, size_t len);

/**
 * Like display_area_write(), but returns once the transfer is queued: the caller may prepare the
 * next pixels meanwhile. `data` must stay untouched until the next display_area_write*() or
 * display_area_end() returns (both wait for the transfer before).
 */
esp_err_t display_area_write_async(uint8_t *data, size_t len);

/** Finish the area (after the last transfer) and deselect the digits. */
esp_err_t display_area_end(void);

/**
 * Brightness 0 (off) .. 255. Uses the PWM of the enable pin if the board has one and `allow_hw`
 * is set, otherwise scales the pixels. Boards whose pin is only known to switch the panels
 * (BOARD_DIM_SWITCH) get the PWM with `allow_hw` too: pass it there only to try it out. `*redraw`
 * (may be NULL) tells whether the pixel scaling changed, i.e. the panels must be drawn again.
 */
esp_err_t display_set_brightness(uint8_t level, bool allow_hw, bool *redraw);

/** Panels on/off, keeps the brightness. Draw again after switching on (the panels are black). */
esp_err_t display_power(bool on);

#ifdef __cplusplus
}
#endif
