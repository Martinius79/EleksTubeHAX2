// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the dimming logic (components/display/dim.c).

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
}

static void test_plan_software(void)
{
    // PWM board without the transistor: pin fully on, pixels scaled
    expect_plan(BOARD_DIM_PWM, true, 40, false, 255, 40);
    expect_plan(BOARD_DIM_PWM, true, 0, false, 0, 0);
    expect_plan(BOARD_DIM_SWITCH, true, 40, true, 255, 40);
    expect_plan(BOARD_DIM_SWITCH, true, 0, true, 0, 0);
    expect_plan(BOARD_DIM_NONE, true, 200, true, 255, 200);
    expect_plan(BOARD_DIM_NONE, false, 200, true, 0, 0);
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

static void test_color_scaling(void)
{
    dim_lut_t lut;
    dim_lut_build(&lut, 255);
    for (uint32_t c = 0; c <= 0xFFFF; c++) {
        TEST_ASSERT_EQUAL_HEX16(c, dim_color(&lut, (uint16_t)c));
    }
    dim_lut_build(&lut, 0);
    TEST_ASSERT_EQUAL_HEX16(0, dim_color(&lut, 0xFFFF));
    dim_lut_build(&lut, 128);
    TEST_ASSERT_EQUAL_HEX16(16 << 11 | 32 << 5 | 16, dim_color(&lut, 0xFFFF));
}

static void test_pixels_big_endian(void)
{
    dim_lut_t lut;
    dim_lut_build(&lut, 128);
    uint8_t px[] = {0xF8, 0x00, 0x00, 0x1F, 0xAA}; // red, blue, odd byte stays
    dim_pixels(&lut, px, sizeof(px));
    const uint8_t want[] = {0x80, 0x00, 0x00, 0x10, 0xAA};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want, px, sizeof(px));
}

void run_dim_tests(void)
{
    RUN_TEST(test_plan_pwm);
    RUN_TEST(test_plan_software);
    RUN_TEST(test_duty);
    RUN_TEST(test_color_scaling);
    RUN_TEST(test_pixels_big_endian);
}
