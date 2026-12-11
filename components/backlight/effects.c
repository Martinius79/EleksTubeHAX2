// SPDX-License-Identifier: GPL-3.0-or-later
// Backlight effects as pure functions of time and parameters.

#include <math.h>

#include "backlight.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

bl_rgb_t bl_hsv(int hue, uint8_t sat, uint8_t val)
{
    hue %= 360;
    if (hue < 0) {
        hue += 360;
    }
    uint8_t region = (uint8_t)(hue / 60);
    uint32_t rem = (uint32_t)(hue % 60) * 255 / 60;
    uint8_t p = (uint8_t)(val * (255 - sat) / 255);
    uint8_t q = (uint8_t)(val * (255 - (sat * rem) / 255) / 255);
    uint8_t t = (uint8_t)(val * (255 - (sat * (255 - rem)) / 255) / 255);
    switch (region) {
        case 0:
            return (bl_rgb_t){val, t, p};
        case 1:
            return (bl_rgb_t){q, val, p};
        case 2:
            return (bl_rgb_t){p, val, t};
        case 3:
            return (bl_rgb_t){p, q, val};
        case 4:
            return (bl_rgb_t){t, p, val};
        default:
            return (bl_rgb_t){val, p, q};
    }
}

static bl_rgb_t scale(uint32_t rgb, unsigned level)
{
    return (bl_rgb_t){(uint8_t)(((rgb >> 16) & 0xFF) * level / 255),
                      (uint8_t)(((rgb >> 8) & 0xFF) * level / 255),
                      (uint8_t)((rgb & 0xFF) * level / 255)};
}

void bl_render(const bl_params_t *p, uint32_t t_ms, int count, bl_rgb_t *out)
{
    uint32_t rainbow = p->rainbow_ms ? p->rainbow_ms : BL_RAINBOW_PERIOD_MS;
    uint32_t pulse = p->pulse_ms ? p->pulse_ms : BL_PULSE_PERIOD_MS;
    uint32_t breath = p->breath_ms ? p->breath_ms : BL_BREATH_PERIOD_MS;
    for (int i = 0; i < count; i++) {
        int pos = p->reversed ? count - 1 - i : i;
        unsigned level = p->brightness;
        switch (p->mode) {
            case BL_MODE_OFF:
            case BL_MODE_COUNT:
                out[i] = (bl_rgb_t){0, 0, 0};
                continue;
            case BL_MODE_CONSTANT:
                break;
            case BL_MODE_RAINBOW: {
                int hue = (int)((uint64_t)(t_ms % rainbow) * 360 / rainbow) +
                          pos * 360 / (count > 0 ? count : 1);
                out[i] = bl_hsv(hue, 255, p->brightness);
                continue;
            }
            case BL_MODE_PULSE: {
                double ph = (double)(t_ms % pulse) / pulse;
                level = (unsigned)(p->brightness * (0.5 - 0.5 * cos(2 * M_PI * ph)) + 0.5);
                break;
            }
            case BL_MODE_BREATH: {
                // exp(sin) curve: long dim phase, gentle swell - looks more natural than a sine
                double ph = (double)(t_ms % breath) / breath;
                double v = (exp(sin(2 * M_PI * ph - M_PI / 2)) - 1 / M_E) / (M_E - 1 / M_E);
                level = (unsigned)(p->brightness * (0.04 + 0.96 * v) + 0.5);
                break;
            }
        }
        out[i] = scale(p->color, level);
    }
}
