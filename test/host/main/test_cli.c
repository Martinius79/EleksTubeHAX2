// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the console argument parsing (components/cli/cli_parse.c).

#include "cli.h"
#include "test_groups.h"
#include "unity.h"

static void test_parse_bool(void)
{
    const char *yes[] = {"1", "true", "On", "YES"}, *no[] = {"0", "false", "OFF", "no"};
    bool b;
    for (int i = 0; i < 4; i++) {
        TEST_ASSERT_EQUAL(ESP_OK, cli_parse_bool(yes[i], &b));
        TEST_ASSERT_TRUE(b);
        TEST_ASSERT_EQUAL(ESP_OK, cli_parse_bool(no[i], &b));
        TEST_ASSERT_FALSE(b);
    }
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_bool("2", &b));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_bool("", &b));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_bool(NULL, &b));
}

static void test_parse_int(void)
{
    int32_t v;
    TEST_ASSERT_EQUAL(ESP_OK, cli_parse_int("255", &v));
    TEST_ASSERT_EQUAL(255, v);
    TEST_ASSERT_EQUAL(ESP_OK, cli_parse_int("0xFF6000", &v));
    TEST_ASSERT_EQUAL(0xFF6000, v);
    TEST_ASSERT_EQUAL(ESP_OK, cli_parse_int("-5", &v));
    TEST_ASSERT_EQUAL(-5, v);
    TEST_ASSERT_EQUAL(ESP_OK, cli_parse_int("0", &v));
    TEST_ASSERT_EQUAL(0, v);
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_int("010", &v)); // no octal surprises
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_int("12abc", &v));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_int(" 12", &v));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_int("", &v));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_int("4294967296", &v)); // > int32
}

static void test_parse_datetime(void)
{
    struct tm t;
    TEST_ASSERT_EQUAL(ESP_OK, cli_parse_datetime("2026-11-28 14:05:09", &t));
    TEST_ASSERT_EQUAL(126, t.tm_year);
    TEST_ASSERT_EQUAL(10, t.tm_mon);
    TEST_ASSERT_EQUAL(28, t.tm_mday);
    TEST_ASSERT_EQUAL(14, t.tm_hour);
    TEST_ASSERT_EQUAL(5, t.tm_min);
    TEST_ASSERT_EQUAL(9, t.tm_sec);
    TEST_ASSERT_EQUAL(-1, t.tm_isdst); // let mktime decide DST
    TEST_ASSERT_EQUAL(ESP_OK, cli_parse_datetime("2026-11-28T07:30", &t));
    TEST_ASSERT_EQUAL(0, t.tm_sec);
    TEST_ASSERT_EQUAL(ESP_OK, cli_parse_datetime("2028-02-29 00:00", &t)); // leap year
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_datetime("2026-02-29 00:00", &t));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_datetime("2026-13-01 00:00", &t));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_datetime("2026-11-28 24:00", &t));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_datetime("1999-01-01 00:00", &t));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_datetime("2026-11-28", &t));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_datetime("2026-11-28 14:05:09x", &t));
}

static void test_parse_hex(void)
{
    uint8_t b[4];
    size_t n = 0;
    TEST_ASSERT_EQUAL(ESP_OK, cli_parse_hex("00fFa5", b, sizeof(b), &n));
    TEST_ASSERT_EQUAL(3, n);
    const uint8_t want[] = {0x00, 0xFF, 0xA5};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(want, b, 3);
    TEST_ASSERT_EQUAL(ESP_OK, cli_parse_hex("01020304", b, sizeof(b), &n));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_hex("0102030405", b, sizeof(b), &n)); // long
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_hex("012", b, sizeof(b), &n));        // odd
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_hex("0g", b, sizeof(b), &n));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cli_parse_hex("", b, sizeof(b), &n));
}

void run_cli_tests(void)
{
    RUN_TEST(test_parse_hex);
    RUN_TEST(test_parse_bool);
    RUN_TEST(test_parse_int);
    RUN_TEST(test_parse_datetime);
}
