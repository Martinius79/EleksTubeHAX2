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

/** Pseudo-random 0..1 from two integers (stable: the same inputs give the same value). */
static double hash01(uint32_t a, uint32_t b)
{
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return (h & 0xFFFFFF) / (double)0xFFFFFF;
}

/** Smooth noise 0..1 for LED `led`: random values every `step` ms, eased in between. */
static double noise(uint32_t t_ms, uint32_t step, int led)
{
    uint32_t k = t_ms / step;
    double f = (double)(t_ms % step) / step;
    f = f * f * (3 - 2 * f);
    return hash01(k, (uint32_t)led) * (1 - f) + hash01(k + 1, (uint32_t)led) * f;
}

static uint32_t mix(uint32_t a, uint32_t b, double f)
{
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    uint32_t out = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        double ca = (a >> sh) & 0xFF, cb = (b >> sh) & 0xFF;
        out |= (uint32_t)(ca + (cb - ca) * f + 0.5) << sh;
    }
    return out;
}

/** Colour of the time of day (keyframes over 24 h, blended): warm at night, cool by day. */
static uint32_t daylight(int32_t day_ms)
{
    static const struct {
        int min;
        uint32_t rgb;
    } KEYS[] = {
        {0, 0xFF1800},       // night: deep red
        {5 * 60, 0xFF1800},  // until 05:00
        {7 * 60, 0xFF9040},  // sunrise: warm
        {10 * 60, 0xD0E0FF}, // morning: cool white
        {14 * 60, 0xFFF4E0}, // day: neutral
        {18 * 60, 0xFFA040}, // evening: warm
        {21 * 60, 0xFF5010}, // late evening: orange
        {23 * 60, 0xFF1800}, // night again
        {24 * 60, 0xFF1800},
    };
    double m = day_ms / 60000.0;
    for (size_t k = 0; k + 1 < sizeof(KEYS) / sizeof(KEYS[0]); k++) {
        if (m < KEYS[k + 1].min) {
            return mix(KEYS[k].rgb, KEYS[k + 1].rgb,
                       (m - KEYS[k].min) / (KEYS[k + 1].min - KEYS[k].min));
        }
    }
    return KEYS[0].rgb;
}

int bl_tube(int led, int count, bool reversed)
{
    int t;
    if (count <= BL_TUBES) {
        t = led * BL_TUBES / (count > 0 ? count : 1);
    } else if (led < BL_TUBES) {
        t = led; // one LED under each tube, then a stripe (IPSTube with 34 LEDs)
    } else {
        t = (led - BL_TUBES) * BL_TUBES / (count - BL_TUBES);
    }
    return reversed ? BL_TUBES - 1 - t : t;
}

void bl_render(const bl_params_t *p, uint32_t t_ms, int count, bl_rgb_t *out)
{
    uint32_t rainbow = p->rainbow_ms ? p->rainbow_ms : BL_RAINBOW_PERIOD_MS;
    uint32_t pulse = p->pulse_ms ? p->pulse_ms : BL_PULSE_PERIOD_MS;
    uint32_t breath = p->breath_ms ? p->breath_ms : BL_BREATH_PERIOD_MS;
    // the clock's own time where known, else the monotonic counter (effects still move)
    uint32_t clock_ms = p->day_ms >= 0 ? (uint32_t)p->day_ms : t_ms;
    for (int i = 0; i < count; i++) {
        int pos = p->reversed ? count - 1 - i : i;
        int tube = bl_tube(i, count, p->reversed); // 0 = left
        unsigned level = p->brightness;
        uint32_t color = p->color;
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
            case BL_MODE_GRADIENT:
                color = mix(p->color, p->color2, count > 1 ? (double)pos / (count - 1) : 0);
                break;
            case BL_MODE_NIXIE: {
                // warm glow with a slight, uneven flicker, like a glow discharge
                double n = noise(t_ms, 90, i);
                level = (unsigned)(p->brightness * (0.82 + 0.18 * n) + 0.5);
                break;
            }
            case BL_MODE_DAYLIGHT:
                color = p->day_ms >= 0 ? daylight(p->day_ms) : p->color;
                break;
            case BL_MODE_SECONDS: {
                // a light steps to the next tube every second, the last one fades out
                uint32_t sec = clock_ms / 1000, frac = clock_ms % 1000;
                int now = (int)(sec % BL_TUBES), prev = (now + BL_TUBES - 1) % BL_TUBES;
                double f = 0;
                if (tube == now) {
                    f = frac < 150 ? frac / 150.0 : 1;
                } else if (tube == prev) {
                    f = frac < 500 ? 1 - frac / 500.0 : 0;
                }
                level = (unsigned)(p->brightness * (0.06 + 0.94 * f) + 0.5);
                break;
            }
            case BL_MODE_DIGIT_FLASH: {
                // the tube whose digit just changed lights up white and fades back
                uint32_t age = p->digit_age_ms[BL_TUBES - 1 - tube]; // digit 0 = right
                if (age < BL_FLASH_MS) {
                    double f = 1 - (double)age / BL_FLASH_MS;
                    color = mix(p->color, 0xFFFFFF, f * 0.7);
                    level = (unsigned)(p->brightness + (255 - p->brightness) * f + 0.5);
                }
                break;
            }
            case BL_MODE_CANDLE: {
                // each LED flickers on its own between deep red and yellow
                double n = noise(t_ms, 70, i), m = noise(t_ms + 5000, 230, i + 17);
                out[i] = bl_hsv((int)(4 + 34 * n), 255,
                                (uint8_t)(p->brightness * (0.45 + 0.55 * (0.6 * n + 0.4 * m))));
                continue;
            }
            case BL_MODE_SPARKLE: {
                // calm base colour, now and then one LED sparkles white
                uint32_t slot = t_ms / 260, in = t_ms % 260;
                level = (unsigned)(p->brightness * 0.45 + 0.5);
                if (hash01(slot, (uint32_t)i) < 0.07) {
                    double f = 1 - in / 260.0;
                    color = mix(p->color, 0xFFFFFF, f);
                    level = (unsigned)(level + (p->brightness - level) * f + 0.5);
                }
                break;
            }
            case BL_MODE_SCANNER: {
                // a light runs left and right with a short tail
                double ph = (double)(t_ms % BL_SCAN_PERIOD_MS) / BL_SCAN_PERIOD_MS;
                double at = (ph < 0.5 ? ph * 2 : 2 - ph * 2) * (count - 1);
                double d = fabs(pos - at);
                double f = d < 1 ? 1 - d : d < 2.5 ? 0.25 * (2.5 - d) / 1.5 : 0;
                level = (unsigned)(p->brightness * f + 0.5);
                break;
            }
        }
        out[i] = scale(color, level);
        // hour chime: a rainbow runs across once at the full hour, over any effect
        if (p->chime && p->day_ms >= 0 && p->day_ms % 3600000 < BL_CHIME_MS) {
            double f = (double)(p->day_ms % 3600000) / BL_CHIME_MS;
            double front = f * (count + 3) - 1.5;
            double d = fabs(pos - front);
            if (d < 3) {
                bl_rgb_t c = bl_hsv((int)(pos * 50 + f * 360), 255, p->brightness);
                double w = 1 - d / 3;
                out[i].r = (uint8_t)(out[i].r * (1 - w) + c.r * w);
                out[i].g = (uint8_t)(out[i].g * (1 - w) + c.g * w);
                out[i].b = (uint8_t)(out[i].b * (1 - w) + c.b * w);
            }
        }
    }
}
