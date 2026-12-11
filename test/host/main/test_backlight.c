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

void run_backlight_tests(void)
{
    RUN_TEST(test_off_and_constant);
    RUN_TEST(test_hsv_primaries);
    RUN_TEST(test_rainbow_moves_and_repeats);
    RUN_TEST(test_pulse_and_breath_ranges);
    RUN_TEST(test_periods_from_settings);
}
