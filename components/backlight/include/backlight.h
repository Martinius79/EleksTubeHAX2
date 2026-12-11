// SPDX-License-Identifier: GPL-3.0-or-later
// WS2812 backlight LEDs behind the displays: effects (pure, host-tested) and the driver.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "board.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BL_MODE_OFF = 0,
    BL_MODE_CONSTANT = 1,
    BL_MODE_RAINBOW = 2,     // hue wheel moving across the LEDs
    BL_MODE_PULSE = 3,       // colour fades in and out (sine)
    BL_MODE_BREATH = 4,      // slow, organic breathing curve
    BL_MODE_GRADIENT = 5,    // fixed colours from led.color (left) to led.color2 (right)
    BL_MODE_NIXIE = 6,       // warm glow with a slight flicker, like a glow discharge
    BL_MODE_DAYLIGHT = 7,    // colour follows the time of day: warm at night, cool by day
    BL_MODE_SECONDS = 8,     // a light steps to the next tube every second
    BL_MODE_DIGIT_FLASH = 9, // a tube lights up when its digit changes
    BL_MODE_CANDLE = 10,     // each LED flickers like a flame
    BL_MODE_SPARKLE = 11,    // base colour with random white sparkles
    BL_MODE_SCANNER = 12,    // a light runs left and right
    BL_MODE_COUNT,
} bl_mode_t;

typedef struct {
    uint8_t r, g, b;
} bl_rgb_t;

#define BL_TUBES 6

typedef struct {
    bl_mode_t mode;
    uint32_t color;     // 0xRRGGBB for constant / pulse / breath
    uint8_t brightness; // 0..255
    bool reversed;      // effect runs right-to-left (direction per board / setting)
    // effect periods in ms (settings led.rainbow, led.pulse, led.breath); 0: the default below
    uint32_t rainbow_ms, pulse_ms, breath_ms;
    uint32_t color2;                 // gradient: colour of the right end (led.color2)
    int32_t day_ms;                  // local time, ms after midnight; -1 if not known
    bool chime;                      // a rainbow runs across at every full hour (led.chime)
    uint32_t digit_age_ms[BL_TUBES]; // ms since digit d changed (0 = right); large: long ago
} bl_params_t;

#define BL_RAINBOW_PERIOD_MS 8000 // one hue cycle (v1 default: 8 s)
#define BL_PULSE_PERIOD_MS   2000 // 30 pulses per minute
#define BL_BREATH_PERIOD_MS  5000 // 12 breaths per minute
#define BL_SCAN_PERIOD_MS    2400 // scanner: once there and back
#define BL_FLASH_MS          700  // digit flash: fade-out
#define BL_CHIME_MS          4000 // hour chime: duration

/** Colours of `count` LEDs at time t_ms (any monotonic ms counter). */
void bl_render(const bl_params_t *p, uint32_t t_ms, int count, bl_rgb_t *out);

/**
 * Tube (0 = left .. BL_TUBES - 1) above LED `led` of `count`: one LED per tube, or with a longer
 * stripe the first BL_TUBES LEDs under the tubes and the rest spread across them.
 */
int bl_tube(int led, int count, bool reversed);

/** HSV (hue 0..359, s/v 0..255) to RGB. */
bl_rgb_t bl_hsv(int hue, uint8_t sat, uint8_t val);

// --- driver (chips) --------------------------------------------------------------------------

/** Start the LEDs of the board; follows the led.* settings (needs cfg_init()). */
esp_err_t backlight_start(const board_profile_t *board);

/** Override the brightness (e.g. night mode); -1 returns to the led.bright setting. */
void backlight_set_level(int level);

/** Digits that changed just now (bit d = digit d, 0 = right), for the digit flash effect. */
void backlight_digits_changed(uint32_t mask);

#ifdef __cplusplus
}
#endif
