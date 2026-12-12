// SPDX-License-Identifier: GPL-3.0-or-later
// Backlight effects as pure functions of time and parameters. Single precision: the ESP32 and
// ESP32-S3 calculate it in hardware.

#include <math.h>

#include "backlight.h"

#define PI_F      3.14159265f
#define E_F       2.71828183f
#define NEON      0xFF8020u // nixie glow: the orange of neon
#define FLAME_LOW 0xFF5A08u // candle: small flame
#define FLAME_HI  0xFF9A2Au // candle: full flame
#define WHITE     0xFFFFFFu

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

/** Rounded, not cut off: at low levels cutting turned orange into red. */
static bl_rgb_t scale(uint32_t rgb, unsigned level)
{
    return (bl_rgb_t){(uint8_t)((((rgb >> 16) & 0xFF) * level + 127) / 255),
                      (uint8_t)((((rgb >> 8) & 0xFF) * level + 127) / 255),
                      (uint8_t)(((rgb & 0xFF) * level + 127) / 255)};
}

static float clamp01(float f)
{
    return f < 0 ? 0 : f > 1 ? 1 : f;
}

static float ease(float f)
{
    f = clamp01(f);
    return f * f * (3 - 2 * f);
}

/** Brightness times f (0..1), rounded. */
static unsigned part(uint8_t brightness, float f)
{
    return (unsigned)(brightness * clamp01(f) + 0.5f);
}

/** Pseudo-random 0..1 from two integers (stable: the same inputs give the same value). */
static float hash01(uint32_t a, uint32_t b)
{
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return (float)(h & 0xFFFF) / 0xFFFF;
}

/** Smooth noise 0..1, one curve per `seed`: random values every `step` ms, eased in between. */
static float noise(uint32_t t_ms, uint32_t step, uint32_t seed)
{
    uint32_t k = t_ms / step;
    float f = ease((float)(t_ms % step) / step);
    return hash01(k, seed) * (1 - f) + hash01(k + 1, seed) * f;
}

static uint32_t mix(uint32_t a, uint32_t b, float f)
{
    f = clamp01(f);
    uint32_t out = 0;
    for (int sh = 0; sh <= 16; sh += 8) {
        float ca = (a >> sh) & 0xFF, cb = (b >> sh) & 0xFF;
        out |= (uint32_t)(ca + (cb - ca) * f + 0.5f) << sh;
    }
    return out;
}

float bl_tube_pos(int i, int n)
{
    return (i + 0.5f) * BL_TUBES / (n > 0 ? n : 1) - 0.5f;
}

/** How much the light of tube `tube` reaches place `at`: full below it, none at its neighbours. */
static float under(float at, int tube)
{
    return 1 - ease((fabsf(at - tube) - 0.25f) / 0.5f);
}

/**
 * Height of the flame under a tube, 0..1: calm most of the time, now and then a draught that
 * makes it flicker. Steps without a common divisor and a shifted time per flame keep the pattern
 * from repeating; a part of the slow movement is common to all flames.
 */
static float flame(uint32_t t_ms, uint32_t seed, int tube)
{
    uint32_t own = seed + (uint32_t)tube, t = t_ms + own * 3511u;
    float calm = 0.35f * noise(t_ms, 2300, seed + 40) + 0.40f * noise(t, 1370, own) +
                 0.25f * noise(t, 590, own + 10);
    float draught = ease((noise(t, 3100, own + 20) - 0.6f) / 0.3f);
    return clamp01(0.45f + 0.55f * calm - draught * 0.45f * noise(t, 170, own + 30));
}

/** Brightness 0..1 of a light at `dot` seen from LED `pos`, with a short tail. */
static float spot(float pos, float dot, int n)
{
    float width = n > 14 ? n / 14.0f : 1; // about the same size on a long stripe
    float d = fabsf(pos - dot) / width;
    return d < 1 ? 1 - 0.75f * d : d < 2.5f ? 0.25f * (2.5f - d) / 1.5f : 0;
}

static uint8_t max8(uint8_t a, uint8_t b)
{
    return a > b ? a : b;
}

/** Hour chime: a rainbow runs across once at the full hour, over any effect. */
static bl_rgb_t chime(const bl_params_t *p, const bl_zone_t *z, int pos, int n, bl_rgb_t under_it)
{
    float f = (float)(p->day_ms % 3600000) / BL_CHIME_MS;
    float unit = (float)n / BL_TUBES, at = pos / unit;
    float d = fabsf(at - (f * (BL_TUBES + 3) - 1.5f));
    if (d >= 3) {
        return under_it;
    }
    bl_rgb_t c = bl_hsv((int)(at * 50 + f * 360), 255, z->brightness);
    float w = 1 - d / 3;
    return (bl_rgb_t){(uint8_t)(under_it.r * (1 - w) + c.r * w),
                      (uint8_t)(under_it.g * (1 - w) + c.g * w),
                      (uint8_t)(under_it.b * (1 - w) + c.b * w)};
}

/** One zone of `n` LEDs. `mirrored`: its first LED is the right one. */
static void render_zone(const bl_params_t *p, const bl_zone_t *z, uint32_t now_ms, uint32_t seed,
                        bool mirrored, int n, bl_rgb_t *out)
{
    // time of the effects that move by themselves; seconds, digit flash and chime follow the clock
    uint32_t t = (uint32_t)((uint64_t)now_ms * (z->speed ? z->speed : 100) / 100);
    uint32_t rainbow = p->rainbow_ms ? p->rainbow_ms : BL_RAINBOW_PERIOD_MS;
    uint32_t pulse = p->pulse_ms ? p->pulse_ms : BL_PULSE_PERIOD_MS;
    uint32_t breath = p->breath_ms ? p->breath_ms : BL_BREATH_PERIOD_MS;
    // the clock's own time where known, else the monotonic counter (effects still move)
    uint32_t clock_ms = p->day_ms >= 0 ? (uint32_t)p->day_ms : now_ms;
    float flames[BL_TUBES];
    for (int k = 0; k < BL_TUBES && z->mode == BL_MODE_CANDLE; k++) {
        flames[k] = flame(t, seed, k);
    }
    for (int i = 0; i < n; i++) {
        int left = mirrored ? n - 1 - i : i;         // place on the clock, from the left
        int pos = z->reversed ? n - 1 - left : left; // place along the effect
        unsigned level = z->brightness;
        uint32_t color = z->color;
        bl_rgb_t px = {0, 0, 0};
        bool done = false; // px is final, no colour x level
        switch (z->mode) {
            case BL_MODE_SAME: // replaced in bl_render()
            case BL_MODE_OFF:
            case BL_MODE_COUNT:
                out[i] = px;
                continue;
            case BL_MODE_CONSTANT:
                break;
            case BL_MODE_RAINBOW:
                px = bl_hsv((int)((uint64_t)(t % rainbow) * 360 / rainbow) - pos * 360 / n, 255,
                            z->brightness);
                done = true;
                break;
            case BL_MODE_PULSE:
                level =
                    part(z->brightness, 0.5f - 0.5f * cosf(2 * PI_F * (float)(t % pulse) / pulse));
                break;
            case BL_MODE_BREATH: {
                // exp(sin) curve: long dim phase, gentle swell - looks more natural than a sine
                float ph = (float)(t % breath) / breath;
                float v = (expf(sinf(2 * PI_F * ph - PI_F / 2)) - 1 / E_F) / (E_F - 1 / E_F);
                level = part(z->brightness, 0.04f + 0.96f * v);
                break;
            }
            case BL_MODE_GRADIENT:
                color = mix(z->color, z->color2, n > 1 ? (float)pos / (n - 1) : 0);
                break;
            case BL_MODE_WAVE: {
                float ph = (float)(t % BL_WAVE_PERIOD_MS) / BL_WAVE_PERIOD_MS - (float)pos / n;
                color = mix(z->color, z->color2, 0.5f - 0.5f * cosf(2 * PI_F * ph));
                break;
            }
            case BL_MODE_NIXIE:
                color = NEON;
                level = part(z->brightness, 0.85f + 0.15f * noise(t, 140, seed + (uint32_t)i));
                break;
            case BL_MODE_SECONDS: {
                // a light steps to the next tube every second, the last one fades out
                uint32_t sec = clock_ms / 1000, frac = clock_ms % 1000;
                int now = (int)(sec % BL_TUBES), prev = (now + BL_TUBES - 1) % BL_TUBES;
                float at = bl_tube_pos(pos, n);
                float f = under(at, now) * clamp01(frac / 150.0f) +
                          under(at, prev) * clamp01(1 - frac / 500.0f);
                level = part(z->brightness, 0.06f + 0.94f * clamp01(f));
                break;
            }
            case BL_MODE_DIGIT_FLASH: {
                // the tube whose digit just changed lights up white and fades back; always at its
                // own place, the direction has no meaning here
                float f = 0, at = bl_tube_pos(left, n);
                for (int d = 0; d < BL_TUBES; d++) { // digit 0 = right
                    uint32_t age = p->digit_age_ms[d];
                    if (age < BL_FLASH_MS) {
                        float v = (1 - (float)age / BL_FLASH_MS) * under(at, BL_TUBES - 1 - d);
                        f = v > f ? v : f;
                    }
                }
                unsigned peak = level * 2 > 255 ? 255 : level * 2; // not glaring at night
                color = mix(z->color, WHITE, f * 0.7f);
                level = (unsigned)(level + (peak - level) * f + 0.5f);
                break;
            }
            case BL_MODE_CANDLE: {
                float at = bl_tube_pos(left, n);
                at = at < 0 ? 0 : at > BL_TUBES - 1 ? BL_TUBES - 1 : at;
                int k = at >= BL_TUBES - 1 ? BL_TUBES - 2 : (int)at;
                float h = flames[k] + (flames[k + 1] - flames[k]) * (at - k);
                color = mix(FLAME_LOW, FLAME_HI, h);
                level = part(z->brightness, 0.25f + 0.75f * h);
                break;
            }
            case BL_MODE_SPARKLE: {
                // calm base colour, now and then one LED sparkles white
                uint32_t slot = t / 260, in = t % 260;
                level = part(z->brightness, 0.45f);
                if (hash01(slot, seed + (uint32_t)i) < 0.07f) {
                    float f = 1 - in / 260.0f;
                    color = mix(z->color, WHITE, f);
                    level = (unsigned)(level + (z->brightness - level) * f + 0.5f);
                }
                break;
            }
            case BL_MODE_SCANNER:
            case BL_MODE_SCANNER2: {
                float ph = (float)(t % BL_SCAN_PERIOD_MS) / BL_SCAN_PERIOD_MS;
                float dot = (ph < 0.5f ? ph * 2 : 2 - ph * 2) * (n - 1);
                px = scale(z->color, part(z->brightness, spot(pos, dot, n)));
                if (z->mode == BL_MODE_SCANNER2) {
                    bl_rgb_t b = scale(z->color2, part(z->brightness, spot(pos, n - 1 - dot, n)));
                    px = (bl_rgb_t){max8(px.r, b.r), max8(px.g, b.g), max8(px.b, b.b)};
                }
                done = true;
                break;
            }
        }
        if (!done) {
            px = scale(color, level);
        }
        if (p->chime && p->day_ms >= 0 && p->day_ms % 3600000 < BL_CHIME_MS) {
            px = chime(p, z, pos, n, px);
        }
        out[i] = px;
    }
}

void bl_render(const bl_params_t *p, uint32_t t_ms, int count, bl_rgb_t *out)
{
    int tubes = count < BL_TUBES ? count : BL_TUBES;
    render_zone(p, &p->tubes, t_ms, 0, p->wired_reversed, tubes, out);
    if (count <= BL_TUBES) {
        return;
    }
    bl_zone_t stripe = p->stripe;
    if (stripe.mode == BL_MODE_SAME) { // only brightness and direction are its own
        stripe.mode = p->tubes.mode;
        stripe.color = p->tubes.color;
        stripe.color2 = p->tubes.color2;
        stripe.speed = p->tubes.speed;
    }
    // the data line goes on from the last tube LED: the stripe runs back to the other side
    render_zone(p, &stripe, t_ms, 100, !p->wired_reversed, count - BL_TUBES, out + BL_TUBES);
}
