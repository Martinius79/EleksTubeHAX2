// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the backlight effects (components/backlight/effects.c).

#include <stdlib.h>
#include <string.h>

#include "backlight.h"
#include "test_groups.h"
#include "unity.h"

#define N 6

static void test_off_and_constant(void)
{
    bl_rgb_t px[N];
    bl_params_t p = {.tubes = {.mode = BL_MODE_OFF, .color = 0xFF8040, .brightness = 255}};
    bl_render(&p, 1234, N, px);
    for (int i = 0; i < N; i++) {
        TEST_ASSERT_EQUAL(0, px[i].r + px[i].g + px[i].b);
    }
    p.tubes.mode = BL_MODE_CONSTANT;
    p.tubes.brightness = 128;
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
    bl_params_t p = {.tubes = {.mode = BL_MODE_RAINBOW, .brightness = 255}};
    bl_render(&p, 0, N, a);
    bl_render(&p, BL_RAINBOW_PERIOD_MS, N, b); // one full cycle later: identical
    bl_render(&p, BL_RAINBOW_PERIOD_MS / 4, N, c);
    TEST_ASSERT_EQUAL_MEMORY(a, b, sizeof(a));
    TEST_ASSERT_NOT_EQUAL(0, memcmp(a, c, sizeof(a)));            // moves over time
    TEST_ASSERT_NOT_EQUAL(0, memcmp(&a[0], &a[3], sizeof(a[0]))); // spread over the LEDs
    // reversed direction mirrors the LED order
    bl_rgb_t r[N];
    p.tubes.reversed = true;
    bl_render(&p, 0, N, r);
    for (int i = 0; i < N; i++) {
        TEST_ASSERT_EQUAL_MEMORY(&a[i], &r[N - 1 - i], sizeof(bl_rgb_t));
    }
}

static void test_pulse_and_breath_ranges(void)
{
    bl_params_t p = {.tubes = {.mode = BL_MODE_PULSE, .color = 0xFFFFFF, .brightness = 200}};
    bl_rgb_t px[1];
    bl_render(&p, 0, 1, px);
    TEST_ASSERT_EQUAL(0, px[0].r); // dark at the start of the period
    bl_render(&p, BL_PULSE_PERIOD_MS / 2, 1, px);
    TEST_ASSERT_EQUAL(200, px[0].r); // full at the middle
    p.tubes.mode = BL_MODE_BREATH;
    int lo = 255, hi = 0;
    for (uint32_t t = 0; t < BL_BREATH_PERIOD_MS; t += 50) {
        bl_render(&p, t, 1, px);
        lo = px[0].r < lo ? px[0].r : lo;
        hi = px[0].r > hi ? px[0].r : hi;
    }
    TEST_ASSERT_INT_WITHIN(2, 8, lo); // never fully dark (4 %)
    TEST_ASSERT_INT_WITHIN(2, 200, hi);
}

static void test_speed_of_pulse_and_rainbow(void)
{
    bl_params_t p = {
        .tubes = {.mode = BL_MODE_PULSE, .color = 0xFFFFFF, .brightness = 200, .speed = 400}};
    bl_rgb_t px[1];
    bl_render(&p, BL_PULSE_PERIOD_MS / 8, 1, px);
    TEST_ASSERT_EQUAL(200, px[0].r); // middle of a pulse at 400 %
    bl_render(&p, BL_PULSE_PERIOD_MS / 4, 1, px);
    TEST_ASSERT_EQUAL(0, px[0].r); // next pulse starts
    p = (bl_params_t){.tubes = {.mode = BL_MODE_RAINBOW, .brightness = 255, .speed = 50}};
    bl_rgb_t a[1], b[1];
    bl_render(&p, 0, 1, a);
    bl_render(&p, 2 * BL_RAINBOW_PERIOD_MS, 1, b);
    TEST_ASSERT_EQUAL_MEMORY(a, b, sizeof(a)); // one cycle takes twice as long
    bl_render(&p, BL_RAINBOW_PERIOD_MS, 1, b);
    TEST_ASSERT_NOT_EQUAL(0, memcmp(a, b, sizeof(a)));
}

static bl_params_t base(bl_mode_t mode)
{
    bl_params_t p = {
        .tubes = {.mode = mode, .color = 0xFF6000, .color2 = 0x0000FF, .brightness = 200},
        .stripe = {.mode = BL_MODE_SAME, .brightness = 200},
        .day_ms = -1};
    for (int d = 0; d < BL_TUBES; d++) {
        p.digit_age_ms[d] = UINT32_MAX;
    }
    return p;
}

#define STRIPE 28
#define ALL    (N + STRIPE)

/** LED of the stripe at place `left` (0 = left): it is wired from right to left. */
static int stripe_led(int left)
{
    return N + STRIPE - 1 - left;
}

static void test_tube_places(void)
{
    for (int i = 0; i < N; i++) {
        TEST_ASSERT_FLOAT_WITHIN(0.001f, i, bl_tube_pos(i, N));
    }
    // 28 LEDs: evenly spread, both ends the same distance outside the outer tubes
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5, bl_tube_pos(0, STRIPE) + bl_tube_pos(STRIPE - 1, STRIPE));
    TEST_ASSERT_FLOAT_WITHIN(0.12f, 0, bl_tube_pos(2, STRIPE));
    TEST_ASSERT_FLOAT_WITHIN(0.12f, 5, bl_tube_pos(25, STRIPE));
}

static void test_zones(void)
{
    // "as the tubes": the same effect once per zone, not one effect across all LEDs
    bl_params_t p = base(BL_MODE_GRADIENT);
    bl_rgb_t b[ALL], c[ALL];
    bl_render(&p, 0, ALL, b);
    TEST_ASSERT_EQUAL_MEMORY(&b[0], &b[stripe_led(0)], sizeof(b[0]));
    TEST_ASSERT_EQUAL_MEMORY(&b[N - 1], &b[stripe_led(STRIPE - 1)], sizeof(b[0]));
    // the tubes show the same with and without a stripe
    bl_render(&p, 0, N, c);
    TEST_ASSERT_EQUAL_MEMORY(c, b, N * sizeof(b[0]));
    // counter-running: the stripe mirrored, the tubes unchanged
    p.stripe.reversed = true;
    bl_render(&p, 0, ALL, c);
    TEST_ASSERT_EQUAL_MEMORY(b, c, N * sizeof(b[0]));
    for (int i = 0; i < STRIPE; i++) {
        TEST_ASSERT_EQUAL_MEMORY(&b[stripe_led(i)], &c[stripe_led(STRIPE - 1 - i)], sizeof(b[0]));
    }
    // an effect, colour and brightness of its own
    p.stripe = (bl_zone_t){.mode = BL_MODE_CONSTANT, .color = 0x00FF00, .brightness = 50};
    bl_render(&p, 0, ALL, c);
    TEST_ASSERT_EQUAL_MEMORY(b, c, N * sizeof(b[0]));
    for (int i = N; i < ALL; i++) {
        TEST_ASSERT_EQUAL_UINT8_ARRAY(((uint8_t[]){0, 50, 0}), &c[i], 3);
    }
    // one zone off, the other on
    p.tubes.mode = BL_MODE_OFF;
    bl_render(&p, 0, ALL, c);
    TEST_ASSERT_EQUAL(0, c[0].r + c[0].g + c[0].b);
    TEST_ASSERT_EQUAL(50, c[N].g);
    // a board with the tube LEDs the other way round
    p = base(BL_MODE_GRADIENT);
    p.wired_reversed = true;
    bl_render(&p, 0, ALL, c);
    TEST_ASSERT_EQUAL_MEMORY(&b[0], &c[N - 1], sizeof(b[0]));
    TEST_ASSERT_EQUAL_MEMORY(&b[stripe_led(0)], &c[N], sizeof(b[0]));
}

/** Middle of the light on the stripe, from the left. */
static float lit_middle(const bl_rgb_t *b)
{
    int low = 255, sum = 0, moment = 0;
    for (int i = 0; i < STRIPE; i++) {
        int g = b[stripe_led(i)].g;
        low = g < low ? g : low;
    }
    for (int i = 0; i < STRIPE; i++) {
        sum += b[stripe_led(i)].g - low;
        moment += (b[stripe_led(i)].g - low) * i;
    }
    return sum ? (float)moment / sum : -1;
}

static void test_stripe_under_the_tubes(void)
{
    static const float CENTRE[N] = {1.83f, 6.5f, 11.17f, 15.83f, 20.5f, 25.17f};
    bl_rgb_t b[ALL];
    bl_params_t p = base(BL_MODE_SECONDS);
    for (int s = 0; s < N; s++) { // seconds: below the lit tube, in the same direction
        p.day_ms = (12 + s) * 1000 + 600;
        bl_render(&p, 0, ALL, b);
        TEST_ASSERT_EQUAL(200, b[s].r);
        TEST_ASSERT_FLOAT_WITHIN(0.3f, CENTRE[s], lit_middle(b));
        int lit = 0;
        for (int i = 0; i < STRIPE; i++) {
            lit += b[stripe_led(i)].r > 100;
        }
        TEST_ASSERT_INT_WITHIN(1, 4, lit); // as wide for every tube
    }
    p.tubes.reversed = true; // runs from right to left
    p.day_ms = 12 * 1000 + 600;
    bl_render(&p, 0, ALL, b);
    TEST_ASSERT_EQUAL(200, b[N - 1].r);
    TEST_ASSERT_TRUE(b[0].r < 30);
    p = base(BL_MODE_DIGIT_FLASH);
    for (int d = 0; d < N; d++) {
        p.digit_age_ms[d] = 0;
        bl_render(&p, 0, ALL, b);
        TEST_ASSERT_EQUAL(255, b[N - 1 - d].r);
        TEST_ASSERT_FLOAT_WITHIN(0.3f, CENTRE[N - 1 - d], lit_middle(b));
        p.digit_age_ms[d] = UINT32_MAX;
    }
}

static void test_speed_and_rounding(void)
{
    bl_params_t p = base(BL_MODE_SCANNER);
    bl_rgb_t a[N], b[N];
    bl_render(&p, 1000, N, a);
    p.tubes.speed = 50;
    bl_render(&p, 2000, N, b);
    TEST_ASSERT_EQUAL_MEMORY(a, b, sizeof(a)); // half the speed: twice the time
    p.tubes.speed = 200;
    bl_render(&p, 500, N, b);
    TEST_ASSERT_EQUAL_MEMORY(a, b, sizeof(a));
    // dim orange stays orange
    p = base(BL_MODE_CONSTANT);
    p.tubes.brightness = 4;
    bl_render(&p, 0, N, b);
    TEST_ASSERT_EQUAL(4, b[0].r);
    TEST_ASSERT_EQUAL(2, b[0].g); // 1.5
}

static void test_two_colours(void)
{
    bl_params_t p = base(BL_MODE_SCANNER2);
    p.tubes.color = 0xFF0000;
    bl_rgb_t b[N], c[N];
    bl_render(&p, 0, N, b); // one light at each end
    TEST_ASSERT_EQUAL_UINT8_ARRAY(((uint8_t[]){200, 0, 0}), &b[0], 3);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(((uint8_t[]){0, 0, 200}), &b[N - 1], 3);
    bl_render(&p, BL_SCAN_PERIOD_MS / 2, N, b); // changed places
    TEST_ASSERT_EQUAL(200, b[0].b);
    TEST_ASSERT_EQUAL(200, b[N - 1].r);
    // colour wave: moves from left to right and repeats
    p.tubes.mode = BL_MODE_WAVE;
    bl_render(&p, 1000, N, b);
    bl_render(&p, 1000 + BL_WAVE_PERIOD_MS, N, c);
    TEST_ASSERT_EQUAL_MEMORY(b, c, sizeof(b));
    bl_render(&p, 1000 + BL_WAVE_PERIOD_MS / N + 1, N, c);
    for (int i = 0; i + 1 < N; i++) {
        TEST_ASSERT_INT_WITHIN(2, b[i].r, c[i + 1].r);
    }
}

static void test_gradient(void)
{
    bl_params_t p = base(BL_MODE_GRADIENT);
    p.tubes.color = 0xFF0000;
    p.tubes.color2 = 0x0000FF;
    p.tubes.brightness = 255;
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
        TEST_ASSERT_TRUE(b[0].r >= 165);
        TEST_ASSERT_INT_WITHIN(2, b[0].r * 0x60 / 0xFF, b[0].g); // the set colour
    }
    // a candle is calm most of the time: small steps from frame to frame
    p = base(BL_MODE_CANDLE);
    int big = 0, frames = 0, last = 0;
    for (uint32_t t = 0; t < 60000; t += 25, frames++) {
        bl_render(&p, t, N, b);
        big += frames && abs(b[0].r - last) > 6;
        last = b[0].r;
    }
    TEST_ASSERT_TRUE(big > 0 && big < frames / 4);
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
    p.tubes.reversed = true;      // the place of a digit does not depend on the direction
    p.digit_age_ms[0] = 0;
    bl_render(&p, 0, N, b);
    TEST_ASSERT_TRUE(b[5].b > 100);
    p.wired_reversed = true; // a board with the LEDs the other way round
    bl_render(&p, 0, N, b);
    TEST_ASSERT_TRUE(b[0].b > 100);
    p.tubes.brightness = 10; // night: bright enough to see, not glaring
    bl_render(&p, 0, N, b);
    TEST_ASSERT_EQUAL(20, b[0].r);
}

static void test_chime(void)
{
    // at the full hour only and when switched on only, over every effect
    const bl_mode_t modes[] = {BL_MODE_CONSTANT, BL_MODE_RAINBOW, BL_MODE_CANDLE, BL_MODE_SCANNER};
    for (size_t m = 0; m < sizeof(modes) / sizeof(modes[0]); m++) {
        bl_params_t p = base(modes[m]);
        bl_rgb_t a[ALL], c[ALL];
        p.day_ms = 15 * 3600 * 1000 + 2000;
        bl_render(&p, 0, ALL, a);
        p.chime = true;
        bl_render(&p, 0, ALL, c);
        TEST_ASSERT_NOT_EQUAL(0, memcmp(a, c, N * sizeof(a[0])));
        TEST_ASSERT_NOT_EQUAL(0, memcmp(a + N, c + N, STRIPE * sizeof(a[0])));
        p.day_ms = 15 * 3600 * 1000 + BL_CHIME_MS + 10;
        bl_render(&p, 0, ALL, c);
        TEST_ASSERT_EQUAL_MEMORY(a, c, sizeof(a));
    }
}

void run_backlight_tests(void)
{
    RUN_TEST(test_off_and_constant);
    RUN_TEST(test_hsv_primaries);
    RUN_TEST(test_rainbow_moves_and_repeats);
    RUN_TEST(test_pulse_and_breath_ranges);
    RUN_TEST(test_speed_of_pulse_and_rainbow);
    RUN_TEST(test_tube_places);
    RUN_TEST(test_zones);
    RUN_TEST(test_stripe_under_the_tubes);
    RUN_TEST(test_speed_and_rounding);
    RUN_TEST(test_two_colours);
    RUN_TEST(test_gradient);
    RUN_TEST(test_flicker_stays_in_range);
    RUN_TEST(test_seconds_and_scanner);
    RUN_TEST(test_digit_flash);
    RUN_TEST(test_chime);
}
