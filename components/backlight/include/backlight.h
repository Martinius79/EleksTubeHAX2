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
    BL_MODE_SAME = -1, // LED stripe only: the effect of the tubes
    BL_MODE_OFF = 0,
    BL_MODE_CONSTANT = 1,
    BL_MODE_RAINBOW = 2,     // hue wheel moving across the LEDs
    BL_MODE_PULSE = 3,       // colour fades in and out (sine)
    BL_MODE_BREATH = 4,      // slow, organic breathing curve
    BL_MODE_GRADIENT = 5,    // fixed colours from colour 1 (left) to colour 2 (right)
    BL_MODE_NIXIE = 6,       // neon orange with a slight flicker, like a glow discharge
    BL_MODE_WAVE = 7,        // colour 1 and colour 2 blend into each other and move along
    BL_MODE_SECONDS = 8,     // a light steps to the next tube every second
    BL_MODE_DIGIT_FLASH = 9, // a tube lights up when its digit changes
    BL_MODE_CANDLE = 10,     // a candle under each tube
    BL_MODE_SPARKLE = 11,    // base colour with random white sparkles
    BL_MODE_SCANNER = 12,    // a light runs left and right
    BL_MODE_SCANNER2 = 13,   // two lights (colour 1 and 2) run against each other
    BL_MODE_COUNT,
} bl_mode_t;

typedef struct {
    uint8_t r, g, b;
} bl_rgb_t;

#define BL_TUBES 6

/** Effect of one zone: the LEDs under the tubes, or the LED stripe below them. */
typedef struct {
    bl_mode_t mode;
    uint32_t color, color2; // 0xRRGGBB
    uint8_t brightness;     // 0..255
    uint16_t speed;         // percent, for every effect that moves by itself; 0: 100
    bool reversed;          // the effect runs from right to left
} bl_zone_t;

/**
 * The first BL_TUBES LEDs sit under the tubes, all further ones are a stripe across the width of
 * the clock (IPSTube with 34 LEDs). Each zone shows its own effect from its left to its right end.
 */
typedef struct {
    bl_zone_t tubes, stripe;
    bool wired_reversed; // LED 0 is under the right tube; the stripe is wired the other way round
    // effect periods in ms at 100 % speed (led.rainbow, led.pulse, led.breath); 0: default below
    uint32_t rainbow_ms, pulse_ms, breath_ms;
    int32_t day_ms;                  // local time, ms after midnight; -1 if not known
    bool chime;                      // a rainbow runs across at every full hour (led.chime)
    uint32_t digit_age_ms[BL_TUBES]; // ms since digit d changed (0 = right); large: long ago
} bl_params_t;

#define BL_RAINBOW_PERIOD_MS 8000  // one hue cycle (v1 default: 8 s)
#define BL_PULSE_PERIOD_MS   2000  // 30 pulses per minute
#define BL_BREATH_PERIOD_MS  5000  // 12 breaths per minute
#define BL_WAVE_PERIOD_MS    10000 // colour wave: once across
#define BL_SCAN_PERIOD_MS    6000  // scanner: once there and back
#define BL_FLASH_MS          700   // digit flash: fade-out
#define BL_CHIME_MS          4000  // hour chime: duration

/** Colours of `count` LEDs at time t_ms (any monotonic ms counter). */
void bl_render(const bl_params_t *p, uint32_t t_ms, int count, bl_rgb_t *out);

/**
 * Place of LED `i` (0 = left) of a zone with `n` LEDs, in tubes: 0.0 = middle of the left tube,
 * 5.0 = middle of the right one. The tubes stand evenly above the stripe.
 */
float bl_tube_pos(int i, int n);

/** HSV (hue 0..359, s/v 0..255) to RGB. */
bl_rgb_t bl_hsv(int hue, uint8_t sat, uint8_t val);

// --- driver (chips) --------------------------------------------------------------------------

/** Start the LEDs of the board; follows the led.* settings (needs cfg_init()). */
esp_err_t backlight_start(const board_profile_t *board);

/** Override the brightness (e.g. night mode); -1 returns to the led.bright setting. */
void backlight_set_level(int level);

/** True if more LEDs than the ones under the tubes are driven (led.count; after the start). */
bool backlight_has_stripe(void);

/** Digits that changed just now (bit d = digit d, 0 = right), for the digit flash effect. */
void backlight_digits_changed(uint32_t mask);

#ifdef __cplusplus
}
#endif
