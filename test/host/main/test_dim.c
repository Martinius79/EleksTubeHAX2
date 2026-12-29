// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the dimming logic (components/display/dim.c).

#include "cs_bits.h"
#include "dim.h"
#include "test_groups.h"
#include "unity.h"

static void expect_plan(board_dim_mode_t mode, bool on, uint8_t level, bool hw, uint8_t pin,
                        uint8_t pixels)
{
    dim_plan_t p = dim_plan(mode, on, level, hw);
    TEST_ASSERT_EQUAL_UINT8(pin, p.pin);
    TEST_ASSERT_EQUAL_UINT8(pixels, p.pixels);
}

static void test_plan_pwm(void)
{
    expect_plan(BOARD_DIM_PWM, true, 40, true, 40, 255);
    expect_plan(BOARD_DIM_PWM, true, 255, true, 255, 255);
    expect_plan(BOARD_DIM_PWM, true, 0, true, 0, 255);
    expect_plan(BOARD_DIM_PWM, false, 40, true, 0, 255);
    // MarvelTubes Mini: brightness register of the IO expander
    expect_plan(BOARD_DIM_I2C_EXPANDER, true, 40, true, 40, 255);
    expect_plan(BOARD_DIM_I2C_EXPANDER, true, 40, false, 255, 40);
}

static void test_plan_software(void)
{
    // PWM board without the transistor: pin fully on, pixels scaled
    expect_plan(BOARD_DIM_PWM, true, 40, false, 255, 40);
    expect_plan(BOARD_DIM_PWM, true, 0, false, 0, 0);
    expect_plan(BOARD_DIM_SWITCH, true, 40, false, 255, 40);
    expect_plan(BOARD_DIM_SWITCH, true, 0, false, 0, 0);
    expect_plan(BOARD_DIM_SWITCH, true, 40, true, 255, 40); // a plain switch never gets PWM
    expect_plan(BOARD_DIM_NONE, true, 200, true, 255, 200);
    expect_plan(BOARD_DIM_NONE, false, 200, true, 0, 0);
}

static void test_cs_bits(void)
{
    // v1: (~digits_map) << 2, shifted out LSB first: digit d is bit d + 2, active low
    TEST_ASSERT_EQUAL_HEX8(0xFC, cs_hc595_byte(0x00, false)); // nothing selected: all high
    TEST_ASSERT_EQUAL_HEX8(0xF8, cs_hc595_byte(0x01, false)); // seconds ones
    TEST_ASSERT_EQUAL_HEX8(0x7C, cs_hc595_byte(0x20, false)); // hours tens
    TEST_ASSERT_EQUAL_HEX8(0x00, cs_hc595_byte(0x3F, false)); // all
    TEST_ASSERT_EQUAL_HEX8(0x7C, cs_hc595_byte(0x01, true));  // mirrored: seconds ones = bit 5
    TEST_ASSERT_EQUAL_HEX8(0xF8, cs_hc595_byte(0x20, true));
    // MarvelTubes Mini: v1 masks per digit 0x7F, 0xBF, 0xDF, 0xFB, 0xFD, 0xFE
    const uint8_t single[6] = {0x7F, 0xBF, 0xDF, 0xFB, 0xFD, 0xFE};
    for (int d = 0; d < 6; d++) {
        TEST_ASSERT_EQUAL_HEX8(single[d], cs_expander_value(1u << d));
    }
    TEST_ASSERT_EQUAL_HEX8(0xFF, cs_expander_value(0));
    TEST_ASSERT_EQUAL_HEX8(0x18, cs_expander_value(0x3F));
}

static void test_duty(void)
{
    TEST_ASSERT_EQUAL_UINT32(0, dim_duty(0, 8));
    TEST_ASSERT_EQUAL_UINT32(256, dim_duty(255, 8)); // permanently on, no glitch
    uint32_t last = 0;
    for (int l = 1; l <= 255; l++) {
        uint32_t d = dim_duty((uint8_t)l, 8);
        TEST_ASSERT_GREATER_THAN_UINT32(last, d); // strictly rising, never 0
        last = d;
    }
    TEST_ASSERT_EQUAL_UINT32(1, dim_duty(1, 4)); // low resolution: still not off
}

/** Sum of one channel over a dimmed 4x4 block of colour `c`. */
static int block_sum(const dim_lut_t *lut, uint16_t c, int shift, int mask)
{
    uint8_t px[32];
    for (int i = 0; i < 32; i += 2) {
        px[i] = c >> 8;
        px[i + 1] = c & 0xFF;
    }
    dim_area_t a;
    dim_area_begin(&a, 0, 0, 4);
    dim_pixels(lut, &a, px, sizeof(px));
    int sum = 0;
    for (int i = 0; i < 32; i += 2) {
        sum += ((px[i] << 8 | px[i + 1]) >> shift) & mask;
    }
    return sum;
}

static void test_color_scaling(void)
{
    dim_lut_t lut;
    dim_area_t a;
    dim_lut_build(&lut, 255); // full: nothing changes
    dim_area_begin(&a, 0, 0, 100);
    for (uint32_t c = 0; c <= 0xFFFF; c++) {
        uint8_t px[2] = {c >> 8, c & 0xFF};
        dim_pixels(&lut, &a, px, 2);
        TEST_ASSERT_EQUAL_HEX16(c, px[0] << 8 | px[1]);
    }
    dim_lut_build(&lut, 0); // off: black
    TEST_ASSERT_EQUAL(0, block_sum(&lut, 0xFFFF, 0, 0xFFFF));
    // 20 %: the light of 20 % PWM is 48 % of the pixel value (gamma 2.2)
    dim_lut_build(&lut, 51);
    TEST_ASSERT_EQUAL(0, block_sum(&lut, 0x0000, 0, 0xFFFF)); // black has no pattern
    TEST_ASSERT_INT_WITHIN(1, 63 * 0.481 * 16, block_sum(&lut, 0xFFFF, 5, 0x3F));
    TEST_ASSERT_INT_WITHIN(1, 31 * 0.481 * 16, block_sum(&lut, 0xFFFF, 11, 0x1F));
    // dark gradient: every step of the picture stays a step of light
    int last = 0;
    for (int v = 1; v < 32; v++) {
        int sum = block_sum(&lut, (uint16_t)(v << 11), 11, 0x1F);
        TEST_ASSERT_GREATER_THAN(last, sum);
        last = sum;
    }
}

static void test_pixels_in_chunks(void)
{
    // the pattern follows the place on the panel, however the area is cut into writes
    dim_lut_t lut;
    dim_lut_build(&lut, 80);
    uint8_t whole[2 * 7 * 9], parts[sizeof(whole)];
    for (size_t i = 0; i < sizeof(whole); i++) {
        whole[i] = parts[i] = (uint8_t)(i * 37);
    }
    dim_area_t a;
    dim_area_begin(&a, 3, 2, 7);
    dim_pixels(&lut, &a, whole, sizeof(whole));
    dim_area_begin(&a, 3, 2, 7);
    dim_pixels(&lut, &a, parts, 10);
    dim_pixels(&lut, &a, parts + 10, 50);
    dim_pixels(&lut, &a, parts + 60, sizeof(parts) - 60);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(whole, parts, sizeof(whole));
    // big-endian, an odd byte at the end stays
    dim_lut_build(&lut, 0);
    uint8_t px[] = {0xF8, 0x00, 0xAA};
    dim_pixels(&lut, &a, px, sizeof(px));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(((uint8_t[]){0, 0, 0xAA}), px, 3);
}

void run_dim_tests(void)
{
    RUN_TEST(test_plan_pwm);
    RUN_TEST(test_plan_software);
    RUN_TEST(test_cs_bits);
    RUN_TEST(test_duty);
    RUN_TEST(test_color_scaling);
    RUN_TEST(test_pixels_in_chunks);
}
