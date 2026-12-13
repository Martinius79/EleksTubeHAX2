// SPDX-License-Identifier: GPL-3.0-or-later
// Dimming logic, see dim.h.

#include "dim.h"

#include <math.h>

#define GAMMA 2.2f // light = value ^ GAMMA on the panels
#define STEPS 32   // fractions of a colour step in the table

dim_plan_t dim_plan(board_dim_mode_t mode, bool on, uint8_t level, bool allow_hw)
{
    bool hw = (mode == BOARD_DIM_PWM || mode == BOARD_DIM_I2C_EXPANDER) && allow_hw;
    if (!on || level == 0) {
        // Black pixels too: boards without (working) enable pin only go dark this way.
        return (dim_plan_t){.pin = 0, .pixels = hw ? 255 : 0};
    }
    if (hw) {
        return (dim_plan_t){.pin = level, .pixels = 255};
    }
    return (dim_plan_t){.pin = 255, .pixels = level};
}

uint32_t dim_duty(uint8_t level, unsigned bits)
{
    uint32_t duty = (level * (1u << bits) + 127) / 255;
    return level && !duty ? 1 : duty;
}

void dim_lut_build(dim_lut_t *lut, uint8_t level)
{
    lut->level = level;
    // The level means light, as with PWM: half the light needs 73 % of the pixel value. This also
    // leaves more of the few RGB565 steps.
    float f = powf(level / 255.0f, 1 / GAMMA) * STEPS;
    for (unsigned i = 0; i < 64; i++) {
        lut->v[i] = (uint16_t)(i * f + 0.5f);
    }
}

void dim_area_begin(dim_area_t *a, uint16_t x, uint16_t y, uint16_t w)
{
    *a = (dim_area_t){.x = x, .y = y, .w = w};
}

void dim_pixels(const dim_lut_t *lut, dim_area_t *a, uint8_t *data, size_t len)
{
    // Ordered dithering: values between two steps become a fine pattern instead of bands. One row
    // off the pattern the faces are made with (tools/facegen), otherwise both would add up.
    static const uint8_t BAYER[4][4] = {
        {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}, {0, 8, 2, 10}};
    for (size_t i = 0; i + 1 < len; i += 2) {
        unsigned t = BAYER[(a->y + a->row) & 3][(a->x + a->col) & 3] * (STEPS / 16) + 1;
        unsigned c = (unsigned)data[i] << 8 | data[i + 1];
        c = (lut->v[c >> 11] + t) / STEPS << 11 | (lut->v[(c >> 5) & 0x3F] + t) / STEPS << 5 |
            (lut->v[c & 0x1F] + t) / STEPS;
        data[i] = (uint8_t)(c >> 8);
        data[i + 1] = (uint8_t)c;
        if (++a->col == a->w) {
            a->col = 0;
            a->row++;
        }
    }
}
