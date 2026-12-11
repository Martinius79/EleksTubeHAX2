// SPDX-License-Identifier: GPL-3.0-or-later
// Dimming logic, see dim.h.

#include "dim.h"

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

static uint8_t scale(unsigned v, uint8_t level)
{
    return (uint8_t)((v * level + 127) / 255);
}

void dim_lut_build(dim_lut_t *lut, uint8_t level)
{
    lut->level = level;
    for (unsigned i = 0; i < 32; i++) {
        lut->r[i] = (uint16_t)(scale(i, level) << 11);
        lut->b[i] = scale(i, level);
    }
    for (unsigned i = 0; i < 64; i++) {
        lut->g[i] = (uint16_t)(scale(i, level) << 5);
    }
}

uint16_t dim_color(const dim_lut_t *lut, uint16_t c)
{
    return lut->r[c >> 11] | lut->g[(c >> 5) & 0x3F] | lut->b[c & 0x1F];
}

void dim_pixels(const dim_lut_t *lut, uint8_t *data, size_t len)
{
    for (size_t i = 0; i + 1 < len; i += 2) {
        uint16_t c = dim_color(lut, (uint16_t)(data[i] << 8 | data[i + 1]));
        data[i] = c >> 8;
        data[i + 1] = c & 0xFF;
    }
}
