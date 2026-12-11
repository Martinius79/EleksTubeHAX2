// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the backlight effects (components/backlight/effects.c).

#include <string.h>

#include "backlight.h"
#include "test_groups.h"
#include "unity.h"

#define N 6

static void test_off_and_constant(void)
{
    bl_rgb_t px[N];
    bl_params_t p = {.mode = BL_MODE_OFF, .color = 0xFF8040, .brightness = 255};
    bl_render(&p, 1234, N, px);
    for (int i = 0; i < N; i++) {
        TEST_ASSERT_EQUAL(0, px[i].r + px[i].g + px[i].b);
    }
    p.mode = BL_MODE_CONSTANT;
    p.brightness = 128;
    bl_render(&p, 99999, N, px);
    for (int i = 0; i < N; i++) {
        TEST_ASSERT_EQUAL(128, px[i].r); // 255 * 128 / 255
        TEST_ASSERT_EQUAL(64, px[i].g);
        TEST_ASSERT_EQUAL(32, px[i].b);
    }
}

static void test_hsv_primaries(void)
{
    bl_rgb_t c = bl_hsv(0, 255, 255);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(((uint8_t[]){255, 0, 0}), &c, 3);
    c = bl_hsv(120, 255, 255);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(((uint8_t[]){0, 255, 0}), &c, 3);
    c = bl_hsv(240, 255, 255);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(((uint8_t[]){0, 0, 255}), &c, 3);
    c = bl_hsv(360 + 120, 255, 255); // wraps
    TEST_ASSERT_EQUAL(255, c.g);
    c = bl_hsv(-120, 255, 255); // negative hue wraps too (240)
    TEST_ASSERT_EQUAL(255, c.b);
}

static void test_rainbow_moves_and_repeats(void)
{
    bl_rgb_t a[N], b[N], c[N];
    bl_params_t p = {.mode = BL_MODE_RAINBOW, .brightness = 255};
    bl_render(&p, 0, N, a);
    bl_render(&p, BL_RAINBOW_PERIOD_MS, N, b); // one full cycle later: identical
    bl_render(&p, BL_RAINBOW_PERIOD_MS / 4, N, c);
    TEST_ASSERT_EQUAL_MEMORY(a, b, sizeof(a));
    TEST_ASSERT_NOT_EQUAL(0, memcmp(a, c, sizeof(a)));            // moves over time
    TEST_ASSERT_NOT_EQUAL(0, memcmp(&a[0], &a[3], sizeof(a[0]))); // spread over the LEDs
    // reversed direction mirrors the LED order
    bl_rgb_t r[N];
    p.reversed = true;
    bl_render(&p, 0, N, r);
    for (int i = 0; i < N; i++) {
        TEST_ASSERT_EQUAL_MEMORY(&a[i], &r[N - 1 - i], sizeof(bl_rgb_t));
    }
}

static void test_pulse_and_breath_ranges(void)
{
    bl_params_t p = {.mode = BL_MODE_PULSE, .color = 0xFFFFFF, .brightness = 200};
    bl_rgb_t px[1];
    bl_render(&p, 0, 1, px);
    TEST_ASSERT_EQUAL(0, px[0].r); // dark at the start of the period
    bl_render(&p, BL_PULSE_PERIOD_MS / 2, 1, px);
    TEST_ASSERT_EQUAL(200, px[0].r); // full at the middle
    p.mode = BL_MODE_BREATH;
    int lo = 255, hi = 0;
    for (uint32_t t = 0; t < BL_BREATH_PERIOD_MS; t += 50) {
        bl_render(&p, t, 1, px);
        lo = px[0].r < lo ? px[0].r : lo;
        hi = px[0].r > hi ? px[0].r : hi;
    }
    TEST_ASSERT_INT_WITHIN(2, 8, lo); // never fully dark (4 %)
    TEST_ASSERT_INT_WITHIN(2, 200, hi);
}

static void test_periods_from_settings(void)
{
    bl_params_t p = {.mode = BL_MODE_PULSE, .color = 0xFFFFFF, .brightness = 200, .pulse_ms = 500};
    bl_rgb_t px[1];
    bl_render(&p, 250, 1, px);
    TEST_ASSERT_EQUAL(200, px[0].r); // middle of a 0.5 s pulse
    bl_render(&p, 500, 1, px);
    TEST_ASSERT_EQUAL(0, px[0].r); // next pulse starts
    p = (bl_params_t){.mode = BL_MODE_RAINBOW, .brightness = 255, .rainbow_ms = 1000};
    bl_rgb_t a[1], b[1];
    bl_render(&p, 0, 1, a);
    bl_render(&p, 1000, 1, b);
    TEST_ASSERT_EQUAL_MEMORY(a, b, sizeof(a)); // one cycle in 1 s
    bl_render(&p, 500, 1, b);
    TEST_ASSERT_NOT_EQUAL(0, memcmp(a, b, sizeof(a)));
}

static bl_params_t base(bl_mode_t mode)
{
    bl_params_t p = {.mode = mode, .color = 0xFF6000, .brightness = 200, .day_ms = -1};
    for (int d = 0; d < BL_TUBES; d++) {
        p.digit_age_ms[d] = UINT32_MAX;
    }
    return p;
}

static void test_tube_mapping(void)
{
    for (int i = 0; i < 6; i++) {
        TEST_ASSERT_EQUAL(i, bl_tube(i, 6, false));
        TEST_ASSERT_EQUAL(5 - i, bl_tube(i, 6, true));
    }
    // IPSTube with the stripe: 6 LEDs under the tubes, 28 spread across them
    TEST_ASSERT_EQUAL(3, bl_tube(3, 34, false));
    TEST_ASSERT_EQUAL(0, bl_tube(6, 34, false));
    TEST_ASSERT_EQUAL(5, bl_tube(33, 34, false));
}

static void test_gradient(void)
{
    bl_params_t p = base(BL_MODE_GRADIENT);
    p.color = 0xFF0000;
    p.color2 = 0x0000FF;
    p.brightness = 255;
    bl_rgb_t b[N];
    bl_render(&p, 0, N, b);
    TEST_ASSERT_EQUAL(255, b[0].r);
    TEST_ASSERT_EQUAL(0, b[0].b);
    TEST_ASSERT_EQUAL(0, b[N - 1].r);
    TEST_ASSERT_EQUAL(255, b[N - 1].b);
    TEST_ASSERT_TRUE(b[2].r > b[3].r && b[2].b < b[3].b); // in between: blended
    bl_render(&p, 12345, N, b + 0);
    TEST_ASSERT_EQUAL(255, b[0].r); // does not move
}

static void test_flicker_stays_in_range(void)
{
    const bl_mode_t modes[] = {BL_MODE_NIXIE, BL_MODE_CANDLE, BL_MODE_SPARKLE};
    for (size_t m = 0; m < sizeof(modes) / sizeof(modes[0]); m++) {
        bl_params_t p = base(modes[m]);
        int lo = 255, hi = 0, changes = 0;
        bl_rgb_t prev[N] = {0}, b[N];
        for (uint32_t t = 0; t < 20000; t += 25) {
            bl_render(&p, t, N, b);
            for (int i = 0; i < N; i++) {
                int v = b[i].r > b[i].g ? b[i].r : b[i].g;
                lo = v < lo ? v : lo;
                hi = v > hi ? v : hi;
            }
            changes += memcmp(prev, b, sizeof(b)) != 0;
            memcpy(prev, b, sizeof(b));
        }
        TEST_ASSERT_TRUE_MESSAGE(lo > 40, "never dark");
        TEST_ASSERT_TRUE_MESSAGE(hi <= 255, "in range");
        TEST_ASSERT_TRUE_MESSAGE(changes > 100, "it moves");
    }
    // nixie glow keeps the colour and stays near full brightness
    bl_params_t p = base(BL_MODE_NIXIE);
    bl_rgb_t b[N];
    for (uint32_t t = 0; t < 5000; t += 50) {
        bl_render(&p, t, N, b);
        TEST_ASSERT_TRUE(b[0].r >= 160 && b[0].b == 0);
    }
}

static void test_seconds_and_scanner(void)
{
    bl_params_t p = base(BL_MODE_SECONDS);
    bl_rgb_t b[N];
    p.day_ms = 7 * 1000 + 600; // second 7: tube 1 lit, tube 0 faded out
    bl_render(&p, 0, N, b);
    TEST_ASSERT_EQUAL(200, b[1].r);
    TEST_ASSERT_TRUE(b[0].r < 30 && b[2].r < 30);
    p.day_ms = 8 * 1000 + 600;
    bl_render(&p, 0, N, b);
    TEST_ASSERT_EQUAL(200, b[2].r);
    p = base(BL_MODE_SCANNER);
    bl_render(&p, 0, N, b); // start: left end
    TEST_ASSERT_EQUAL(200, b[0].r);
    TEST_ASSERT_EQUAL(0, b[N - 1].r);
    bl_render(&p, BL_SCAN_PERIOD_MS / 2, N, b); // half way: right end
    TEST_ASSERT_EQUAL(200, b[N - 1].r);
    TEST_ASSERT_EQUAL(0, b[0].r);
}

static void test_digit_flash(void)
{
    bl_params_t p = base(BL_MODE_DIGIT_FLASH);
    bl_rgb_t b[N];
    bl_render(&p, 0, N, b);
    TEST_ASSERT_EQUAL(200, b[5].r); // nothing changed: base colour
    TEST_ASSERT_EQUAL(0, b[5].b);
    p.digit_age_ms[0] = 0; // the seconds digit (right tube) changed just now
    bl_render(&p, 0, N, b);
    TEST_ASSERT_EQUAL(255, b[5].r);
    TEST_ASSERT_TRUE(b[5].b > 100); // white-ish
    TEST_ASSERT_EQUAL(0, b[0].b);   // the other tubes stay
    p.digit_age_ms[0] = BL_FLASH_MS;
    bl_render(&p, 0, N, b);
    TEST_ASSERT_EQUAL(0, b[5].b); // faded back
    p.reversed = true;            // a board with the digits the other way round
    p.digit_age_ms[0] = 0;
    bl_render(&p, 0, N, b);
    TEST_ASSERT_TRUE(b[0].b > 100);
}

static void test_daylight_and_chime(void)
{
    bl_params_t p = base(BL_MODE_DAYLIGHT);
    p.brightness = 255;
    bl_rgb_t night[N], noon[N];
    p.day_ms = 2 * 3600 * 1000;
    bl_render(&p, 0, N, night);
    p.day_ms = 12 * 3600 * 1000;
    bl_render(&p, 0, N, noon);
    TEST_ASSERT_TRUE(night[0].b < 20 && night[0].g < 60); // deep red at night
    TEST_ASSERT_TRUE(noon[0].b > 150);                    // white by day
    p.day_ms = -1;                                        // no time yet: the set colour
    bl_render(&p, 0, N, night);
    TEST_ASSERT_EQUAL(0x60, night[0].g);
    // chime: only at the full hour, only when switched on
    p = base(BL_MODE_CONSTANT);
    p.brightness = 255;
    bl_rgb_t a[N], c[N];
    p.day_ms = 15 * 3600 * 1000 + 2000;
    bl_render(&p, 0, N, a);
    p.chime = true;
    bl_render(&p, 0, N, c);
    TEST_ASSERT_NOT_EQUAL(0, memcmp(a, c, sizeof(a)));
    p.day_ms = 15 * 3600 * 1000 + BL_CHIME_MS + 10;
    bl_render(&p, 0, N, c);
    TEST_ASSERT_EQUAL_MEMORY(a, c, sizeof(a));
}

void run_backlight_tests(void)
{
    RUN_TEST(test_off_and_constant);
    RUN_TEST(test_hsv_primaries);
    RUN_TEST(test_rainbow_moves_and_repeats);
    RUN_TEST(test_pulse_and_breath_ranges);
    RUN_TEST(test_periods_from_settings);
    RUN_TEST(test_tube_mapping);
    RUN_TEST(test_gradient);
    RUN_TEST(test_flicker_stays_in_range);
    RUN_TEST(test_seconds_and_scanner);
    RUN_TEST(test_digit_flash);
    RUN_TEST(test_daylight_and_chime);
}
