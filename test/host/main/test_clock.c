// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for components/clock (digits, 12/24 h, night window, manual overrides).

#include <string.h>

#include "clock.h"
#include "test_groups.h"
#include "unity.h"

/** Digits as text "HH:MM:SS" (left to right), '_' for a blank digit. */
static const char *digits_str(int h, int m, int s, bool h24, bool lead0)
{
    static char out[9];
    struct tm t = {.tm_hour = h, .tm_min = m, .tm_sec = s};
    uint8_t d[BOARD_NUM_DIGITS];
    clock_digits(&t, h24, lead0, d);
    const int order[6] = {5, 4, 3, 2, 1, 0}; // hours tens is digit 5 (leftmost)
    int k = 0;
    for (int i = 0; i < 6; i++) {
        uint8_t v = d[order[i]];
        out[k++] = v == CLOCK_BLANK ? '_' : (char)('0' + v);
        if (i == 1 || i == 3) {
            out[k++] = ':';
        }
    }
    out[k] = '\0';
    return out;
}

static void test_digits_24h(void)
{
    TEST_ASSERT_EQUAL_STRING("_0:00:00", digits_str(0, 0, 0, true, false));
    TEST_ASSERT_EQUAL_STRING("00:00:00", digits_str(0, 0, 0, true, true));
    TEST_ASSERT_EQUAL_STRING("_7:05:09", digits_str(7, 5, 9, true, false));
    TEST_ASSERT_EQUAL_STRING("13:45:30", digits_str(13, 45, 30, true, false));
    TEST_ASSERT_EQUAL_STRING("23:59:59", digits_str(23, 59, 59, true, true));
}

static void test_digits_12h(void)
{
    TEST_ASSERT_EQUAL_STRING("12:00:00", digits_str(0, 0, 0, false, false)); // midnight
    TEST_ASSERT_EQUAL_STRING("_1:15:00", digits_str(1, 15, 0, false, false));
    TEST_ASSERT_EQUAL_STRING("01:15:00", digits_str(1, 15, 0, false, true));
    TEST_ASSERT_EQUAL_STRING("12:30:00", digits_str(12, 30, 0, false, false)); // noon
    TEST_ASSERT_EQUAL_STRING("_1:00:00", digits_str(13, 0, 0, false, false));
    TEST_ASSERT_EQUAL_STRING("11:59:59", digits_str(23, 59, 59, false, false));
    struct tm am = {.tm_hour = 11}, pm = {.tm_hour = 12};
    TEST_ASSERT_FALSE(clock_is_pm(&am));
    TEST_ASSERT_TRUE(clock_is_pm(&pm));
}

static void expect_time(const char *want, int h, int s, clock_style_t style)
{
    struct tm t = {.tm_hour = h, .tm_min = 45, .tm_sec = s};
    uint8_t d[BOARD_NUM_DIGITS];
    clock_time_digits(&t, &style, d);
    char out[BOARD_NUM_DIGITS + 1] = "";
    for (int i = 0; i < BOARD_NUM_DIGITS; i++) {
        uint8_t v = d[BOARD_NUM_DIGITS - 1 - i];
        out[i] = v == CLOCK_BLANK   ? '_'
                 : v == CLOCK_COLON ? ':'
                 : v == CLOCK_AM    ? 'A'
                 : v == CLOCK_PM    ? 'P'
                                    : (char)('0' + v);
    }
    TEST_ASSERT_EQUAL_STRING(want, out);
}

static void test_four_digits(void)
{
    clock_style_t st = {.h24 = true, .leading_zero = true, .blink = true, .ampm = true};
    expect_time("074531", 7, 31, st);
    st.layout = CLOCK_LAYOUT_LEFT;
    expect_time("07:45_", 7, 30, st);
    expect_time("07_45_", 7, 31, st); // blinking
    st.blink = false;
    expect_time("07:45_", 7, 31, st);
    st.layout = CLOCK_LAYOUT_RIGHT;
    expect_time("_07:45", 7, 31, st);
    st.leading_zero = false;
    expect_time("__7:45", 7, 31, st);
    st.h24 = false;
    expect_time("A_7:45", 7, 31, st);
    expect_time("P_7:45", 19, 31, st);
    expect_time("A12:45", 0, 31, st);
    st.layout = CLOCK_LAYOUT_LEFT;
    expect_time("12:45P", 12, 31, st);
    st.ampm = false;
    expect_time("12:45_", 12, 31, st);
}

static void expect_date(const char *want, clock_date_format_t format, bool dots)
{
    struct tm t = {.tm_mday = 4, .tm_mon = 11, .tm_year = 126}; // 4 December 2026
    uint8_t d[BOARD_NUM_DIGITS];
    clock_date_digits(&t, format, dots, d);
    char out[2 * BOARD_NUM_DIGITS + 1] = "";
    int n = 0;
    for (int i = BOARD_NUM_DIGITS - 1; i >= 0; i--) {
        out[n++] = (char)('0' + (d[i] & ~CLOCK_WITH_DOT));
        if (d[i] & CLOCK_WITH_DOT) {
            out[n++] = '.';
        }
    }
    TEST_ASSERT_EQUAL_STRING(want, out);
}

static void test_date_digits(void)
{
    expect_date("041226", CLOCK_DATE_DMY, false);
    expect_date("120426", CLOCK_DATE_MDY, false);
    expect_date("261204", CLOCK_DATE_YMD, false);
    expect_date("04.12.26", CLOCK_DATE_DMY, true);
    expect_date("12.04.26", CLOCK_DATE_MDY, true);
    expect_date("26.12.04", CLOCK_DATE_YMD, true);
}

/** Seconds of the hour from 10:00 in which the date is shown. */
static int date_seconds(clock_date_mode_t mode, int every, int secs)
{
    int n = 0;
    for (int i = 0; i < 3600; i++) {
        struct tm t = {.tm_hour = 10, .tm_min = i / 60, .tm_sec = i % 60};
        n += clock_date_shown(&t, mode, every, secs);
    }
    return n;
}

static void test_date_alternates(void)
{
    TEST_ASSERT_EQUAL(0, date_seconds(CLOCK_DATE_OFF, 60, 5));
    TEST_ASSERT_EQUAL(3600, date_seconds(CLOCK_DATE_ONLY, 60, 5));
    TEST_ASSERT_EQUAL(60 * 5, date_seconds(CLOCK_DATE_ALTERNATING, 60, 5));
    TEST_ASSERT_EQUAL(5, date_seconds(CLOCK_DATE_ALTERNATING, 3600, 5));
    TEST_ASSERT_EQUAL(1800, date_seconds(CLOCK_DATE_ALTERNATING, 10, 60)); // at most half
    const struct tm before = {.tm_sec = 29}, first = {.tm_sec = 30}, last = {.tm_sec = 34},
                    after = {.tm_sec = 35};
    TEST_ASSERT_FALSE(clock_date_shown(&before, CLOCK_DATE_ALTERNATING, 60, 5));
    TEST_ASSERT_TRUE(clock_date_shown(&first, CLOCK_DATE_ALTERNATING, 60, 5));
    TEST_ASSERT_TRUE(clock_date_shown(&last, CLOCK_DATE_ALTERNATING, 60, 5));
    TEST_ASSERT_FALSE(clock_date_shown(&after, CLOCK_DATE_ALTERNATING, 60, 5));
}

static void test_window_with_and_without_midnight_wrap(void)
{
    // 22:00-07:00 wraps over midnight
    TEST_ASSERT_FALSE(clock_in_window(21 * 60 + 59, 22 * 60, 7 * 60));
    TEST_ASSERT_TRUE(clock_in_window(22 * 60, 22 * 60, 7 * 60));
    TEST_ASSERT_TRUE(clock_in_window(0, 22 * 60, 7 * 60));
    TEST_ASSERT_TRUE(clock_in_window(6 * 60 + 59, 22 * 60, 7 * 60));
    TEST_ASSERT_FALSE(clock_in_window(7 * 60, 22 * 60, 7 * 60));
    // 01:00-05:00 inside one day
    TEST_ASSERT_FALSE(clock_in_window(0, 60, 300));
    TEST_ASSERT_TRUE(clock_in_window(60, 60, 300));
    TEST_ASSERT_FALSE(clock_in_window(300, 60, 300));
    // start == end: never night
    TEST_ASSERT_FALSE(clock_in_window(600, 600, 600));
    struct tm t = {.tm_hour = 22, .tm_min = 30};
    TEST_ASSERT_EQUAL(1350, clock_minute_of_day(&t));
}

static const clock_night_cfg_t CFG = {.enabled = true,
                                      .start = 22 * 60,
                                      .end = 7 * 60,
                                      .day = {.display = 255, .backlight = 128},
                                      .night = {.display = 40, .backlight = 20}};

static void test_night_levels_follow_the_window(void)
{
    clock_night_t st = {0};
    clock_levels_t lv;
    TEST_ASSERT_TRUE(clock_night_update(&st, &CFG, 12 * 60, &lv)); // first call: "changed"
    TEST_ASSERT_EQUAL(255, lv.display);
    TEST_ASSERT_FALSE(clock_night_update(&st, &CFG, 13 * 60, &lv));
    TEST_ASSERT_TRUE(clock_night_update(&st, &CFG, 22 * 60, &lv)); // night begins
    TEST_ASSERT_EQUAL(40, lv.display);
    TEST_ASSERT_EQUAL(20, lv.backlight);
    TEST_ASSERT_TRUE(clock_night_update(&st, &CFG, 7 * 60, &lv)); // morning
    TEST_ASSERT_EQUAL(255, lv.display);

    clock_night_cfg_t off = CFG;
    off.enabled = false;
    clock_night_t st2 = {0};
    clock_night_update(&st2, &off, 23 * 60, &lv);
    TEST_ASSERT_EQUAL(255, lv.display); // disabled: always day levels
}

static void test_manual_change_lasts_until_the_period_changes(void)
{
    clock_night_t st = {0};
    clock_levels_t lv;
    clock_night_update(&st, &CFG, 22 * 60 + 5, &lv); // night
    clock_night_set_display(&st, 120);               // user brightens the night
    clock_night_set_backlight(&st, 0);               // and switches the backlight off
    // every following minute of the same night keeps the manual levels (no hourly reset)
    for (int m = 22 * 60 + 6; m < 24 * 60 + 7 * 60; m += 37) {
        clock_night_update(&st, &CFG, m % (24 * 60), &lv);
        TEST_ASSERT_EQUAL(120, lv.display);
        TEST_ASSERT_EQUAL(0, lv.backlight);
    }
    TEST_ASSERT_TRUE(clock_night_update(&st, &CFG, 7 * 60, &lv)); // day: overrides dropped
    TEST_ASSERT_EQUAL(255, lv.display);
    TEST_ASSERT_EQUAL(128, lv.backlight);
    clock_night_set_display(&st, 200); // a manual day level ends with the next night
    clock_night_update(&st, &CFG, 21 * 60, &lv);
    TEST_ASSERT_EQUAL(200, lv.display);
    clock_night_update(&st, &CFG, 22 * 60, &lv);
    TEST_ASSERT_EQUAL(40, lv.display);
}

static void test_changed_mask(void)
{
    uint8_t a[6] = {9, 5, 9, 5, 3, 2}, b[6] = {0, 0, 0, 0, 4, 2}; // 23:59:59 -> 24:00:00
    TEST_ASSERT_EQUAL_HEX8(0x1F, clock_changed(a, b, false));     // all but hours tens
    TEST_ASSERT_EQUAL_HEX8(0x00, clock_changed(a, a, false));
    TEST_ASSERT_EQUAL_HEX8(0x3F, clock_changed(a, a, true));
    memcpy(b, a, sizeof(b));
    b[0] = 0; // only the seconds ones changed
    TEST_ASSERT_EQUAL_HEX8(0x01, clock_changed(a, b, false));
}

static void expect_power(const clock_power_t *p, bool display, int led, int led2)
{
    TEST_ASSERT_EQUAL(display, p->display);
    TEST_ASSERT_EQUAL(led, p->led);
    TEST_ASSERT_EQUAL(led2, p->led2);
}

static void test_power_button(void)
{
    clock_power_t p = {.display = true, .led = 6, .led2 = -1};
    for (int round = 0; round < 2; round++) {
        clock_power_next(&p, true);
        expect_power(&p, true, 0, -1); // LEDs off
        clock_power_next(&p, true);
        expect_power(&p, false, 0, -1); // everything off
        clock_power_next(&p, true);
        expect_power(&p, true, 6, -1); // everything on
    }
    p = (clock_power_t){.display = true, .led = 0, .led2 = 8}; // only the stripe
    clock_power_next(&p, true);
    expect_power(&p, true, 0, 0);
    clock_power_next(&p, true);
    clock_power_next(&p, true);
    expect_power(&p, true, 0, 8);
    p = (clock_power_t){.display = true, .led = 0, .led2 = -1}; // LEDs disabled by the user
    clock_power_next(&p, true);
    expect_power(&p, false, 0, -1);
    clock_power_next(&p, true);
    expect_power(&p, true, 0, -1);
    p = (clock_power_t){.display = true, .led = 2, .led2 = 0}; // LEDs dark at night: one press
    clock_power_next(&p, false);
    expect_power(&p, false, 0, 0);
    p.led = 3; // switched on from elsewhere: kept
    clock_power_next(&p, false);
    expect_power(&p, true, 3, 0);
}

void run_clock_tests(void)
{
    RUN_TEST(test_digits_24h);
    RUN_TEST(test_digits_12h);
    RUN_TEST(test_four_digits);
    RUN_TEST(test_date_digits);
    RUN_TEST(test_date_alternates);
    RUN_TEST(test_window_with_and_without_midnight_wrap);
    RUN_TEST(test_night_levels_follow_the_window);
    RUN_TEST(test_manual_change_lasts_until_the_period_changes);
    RUN_TEST(test_changed_mask);
    RUN_TEST(test_power_button);
}
