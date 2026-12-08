// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the safe mode crash counter (components/safemode/safemode_logic.c).

#include <string.h>

#include "safemode.h"
#include "test_groups.h"
#include "unity.h"

static void test_garbage_is_a_clean_start(void)
{
    safemode_rtc_t rtc;
    memset(&rtc, 0xA5, sizeof(rtc)); // RTC memory after a power loss
    uint32_t n = 99;
    TEST_ASSERT_FALSE(safemode_boot(&rtc, SAFEMODE_RESET_CLEAN, &n));
    TEST_ASSERT_EQUAL(0, n);
    memset(&rtc, 0xA5, sizeof(rtc));
    TEST_ASSERT_FALSE(safemode_boot(&rtc, SAFEMODE_RESET_CRASH, &n));
    TEST_ASSERT_EQUAL(1, n); // a garbage count is not trusted
}

static void test_three_crashes_in_a_row(void)
{
    safemode_rtc_t rtc = {0};
    uint32_t n = 0;
    TEST_ASSERT_FALSE(safemode_boot(&rtc, SAFEMODE_RESET_CLEAN, &n));
    TEST_ASSERT_FALSE(safemode_boot(&rtc, SAFEMODE_RESET_CRASH, &n));
    TEST_ASSERT_FALSE(safemode_boot(&rtc, SAFEMODE_RESET_CRASH, &n));
    TEST_ASSERT_TRUE(safemode_boot(&rtc, SAFEMODE_RESET_CRASH, &n));
    TEST_ASSERT_EQUAL(SAFEMODE_CRASHES, n);
    // the start after safe mode is normal again, even after another crash
    TEST_ASSERT_FALSE(safemode_boot(&rtc, SAFEMODE_RESET_CRASH, &n));
    TEST_ASSERT_EQUAL(1, n);
}

static void test_clean_reset_or_stable_run_clears(void)
{
    safemode_rtc_t rtc = {0};
    safemode_boot(&rtc, SAFEMODE_RESET_CLEAN, NULL);
    safemode_boot(&rtc, SAFEMODE_RESET_CRASH, NULL);
    safemode_boot(&rtc, SAFEMODE_RESET_CRASH, NULL);
    TEST_ASSERT_FALSE(safemode_boot(&rtc, SAFEMODE_RESET_CLEAN, NULL)); // restart on request
    safemode_boot(&rtc, SAFEMODE_RESET_CRASH, NULL);
    safemode_boot(&rtc, SAFEMODE_RESET_CRASH, NULL);
    safemode_stable(&rtc); // ran for a minute
    TEST_ASSERT_FALSE(safemode_boot(&rtc, SAFEMODE_RESET_CRASH, NULL));
    TEST_ASSERT_FALSE(safemode_boot(&rtc, SAFEMODE_RESET_CRASH, NULL));
    TEST_ASSERT_TRUE(safemode_boot(&rtc, SAFEMODE_RESET_CRASH, NULL));
}

static void test_forced_once(void)
{
    safemode_rtc_t rtc;
    memset(&rtc, 0xFF, sizeof(rtc));
    safemode_force(&rtc);
    uint32_t n = 99;
    TEST_ASSERT_TRUE(safemode_boot(&rtc, SAFEMODE_RESET_CLEAN, &n));
    TEST_ASSERT_EQUAL(0, n);
    TEST_ASSERT_FALSE(safemode_boot(&rtc, SAFEMODE_RESET_CLEAN, &n));
}

void run_safemode_tests(void)
{
    RUN_TEST(test_garbage_is_a_clean_start);
    RUN_TEST(test_three_crashes_in_a_row);
    RUN_TEST(test_clean_reset_or_stable_run_clears);
    RUN_TEST(test_forced_once);
}
