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
    BL_MODE_RAINBOW = 2, // hue wheel moving across the LEDs
    BL_MODE_PULSE = 3,   // colour fades in and out (sine)
    BL_MODE_BREATH = 4,  // slow, organic breathing curve
    BL_MODE_COUNT,
} bl_mode_t;

typedef struct {
    uint8_t r, g, b;
} bl_rgb_t;

typedef struct {
    bl_mode_t mode;
    uint32_t color;     // 0xRRGGBB for constant / pulse / breath
    uint8_t brightness; // 0..255
    bool reversed;      // effect runs right-to-left (direction per board / setting)
    // effect periods in ms (settings led.rainbow, led.pulse, led.breath); 0: the default below
    uint32_t rainbow_ms, pulse_ms, breath_ms;
} bl_params_t;

#define BL_RAINBOW_PERIOD_MS 8000 // one hue cycle (v1 default: 8 s)
#define BL_PULSE_PERIOD_MS   2000 // 30 pulses per minute
#define BL_BREATH_PERIOD_MS  5000 // 12 breaths per minute

/** Colours of `count` LEDs at time t_ms (any monotonic ms counter). */
void bl_render(const bl_params_t *p, uint32_t t_ms, int count, bl_rgb_t *out);

/** HSV (hue 0..359, s/v 0..255) to RGB. */
bl_rgb_t bl_hsv(int hue, uint8_t sat, uint8_t val);

// --- driver (chips) --------------------------------------------------------------------------

/** Start the LEDs of the board; follows the led.* settings (needs cfg_init()). */
esp_err_t backlight_start(const board_profile_t *board);

/** Override the brightness (e.g. night mode); -1 returns to the led.bright setting. */
void backlight_set_level(int level);

#ifdef __cplusplus
}
#endif
