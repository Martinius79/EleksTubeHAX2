// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for components/timekeeping (time zone table, DST transitions, time source).

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "config.h"
#include "test_groups.h"
#include "timekeeping.h"
#include "unity.h"

/** Local wall time for a UTC epoch in the given zone, as "YYYY-MM-DD HH:MM:SS ZZZ". */
static const char *local(const char *zone, time_t t)
{
    static char buf[48];
    TEST_ASSERT_EQUAL_MESSAGE(ESP_OK, tz_apply(zone), zone);
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S %Z", &tm);
    return buf;
}

static void test_table_sorted_and_searchable(void)
{
    TEST_ASSERT_GREATER_THAN(500, tz_count());
    for (size_t i = 0; i < tz_count(); i++) {
        const char *name = tz_name_at(i);
        if (i > 0) {
            TEST_ASSERT_LESS_THAN_MESSAGE(0, strcmp(tz_name_at(i - 1), name), name);
        }
        TEST_ASSERT_NOT_NULL_MESSAGE(tz_posix(name), name); // binary search finds every entry
    }
    TEST_ASSERT_NULL(tz_name_at(tz_count()));
    TEST_ASSERT_NULL(tz_posix("Mars/Olympus_Mons"));
    TEST_ASSERT_NULL(tz_posix(NULL));
    TEST_ASSERT_NULL(tz_posix("europe/berlin")); // names are case sensitive
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, tz_apply("Nowhere/Town"));
    TEST_ASSERT_EQUAL_STRING("CET-1CEST,M3.5.0,M10.5.0/3", tz_posix("Europe/Berlin"));
    TEST_ASSERT_EQUAL_STRING(tz_posix("Europe/Kyiv"), tz_posix("Europe/Kiev")); // link name
    TEST_ASSERT_EQUAL(5, strlen(tz_version()));                                 // e.g. 2026f
}

static void test_dst_europe_berlin(void)
{
    TEST_ASSERT_EQUAL_STRING("2026-03-29 01:59:59 CET", local("Europe/Berlin", 1774745999));
    TEST_ASSERT_EQUAL_STRING("2026-03-29 03:00:00 CEST", local("Europe/Berlin", 1774746000));
    TEST_ASSERT_EQUAL_STRING("2026-10-25 02:59:59 CEST", local("Europe/Berlin", 1792889999));
    TEST_ASSERT_EQUAL_STRING("2026-10-25 02:00:00 CET", local("Europe/Berlin", 1792890000));
}

static void test_dst_new_york_and_sydney(void)
{
    TEST_ASSERT_EQUAL_STRING("2026-03-08 01:59:59 EST", local("America/New_York", 1772953199));
    TEST_ASSERT_EQUAL_STRING("2026-03-08 03:00:00 EDT", local("America/New_York", 1772953200));
    // southern hemisphere: DST ends in April, starts in October
    TEST_ASSERT_EQUAL_STRING("2026-04-05 02:59:59 AEDT", local("Australia/Sydney", 1775318399));
    TEST_ASSERT_EQUAL_STRING("2026-04-05 02:00:00 AEST", local("Australia/Sydney", 1775318400));
    TEST_ASSERT_EQUAL_STRING("2026-10-04 01:59:59 AEST", local("Australia/Sydney", 1791043199));
    TEST_ASSERT_EQUAL_STRING("2026-10-04 03:00:00 AEDT", local("Australia/Sydney", 1791043200));
}

static void test_odd_offsets(void)
{
    TEST_ASSERT_EQUAL_STRING("2026-07-01 17:30:00 IST", local("Asia/Kolkata", 1782907200));
    // Chatham: +12:45 in winter (July), +13:45 in summer (January), numeric abbreviations
    TEST_ASSERT_EQUAL_STRING("2026-07-02 00:45:00 +1245", local("Pacific/Chatham", 1782907200));
    TEST_ASSERT_EQUAL_STRING("2026-01-16 01:45:00 +1345", local("Pacific/Chatham", 1768478400));
    TEST_ASSERT_EQUAL_STRING("2026-07-01 12:00:00 UTC", local("Etc/UTC", 1782907200));
}

static void test_time_source(void)
{
    TEST_ASSERT_FALSE(tk_time_plausible(0));
    TEST_ASSERT_FALSE(tk_time_plausible(1704067200)); // 2024-01-01
    TEST_ASSERT_TRUE(tk_time_plausible(1782907200));
    tk_set_source(TK_SOURCE_NTP, 1782907200);
    TEST_ASSERT_EQUAL(TK_SOURCE_NTP, tk_source());
    TEST_ASSERT_EQUAL(1782907200, tk_last_set());
    TEST_ASSERT_EQUAL_STRING("ntp", tk_source_name(tk_source()));
    tk_set_source(TK_SOURCE_NONE, 0);
}

static void test_time_zone_follows_setting(void)
{
    static cfg_mem_store_t store;
    cfg_backend_t backend;
    cfg_deinit();
    memset(&store, 0, sizeof(store));
    cfg_backend_mem(&backend, &store);
    TEST_ASSERT_EQUAL(ESP_OK, cfg_init(&backend, NULL, 0, 0));
    TEST_ASSERT_EQUAL(ESP_OK, tk_init());
    TEST_ASSERT_EQUAL_STRING("CET-1CEST,M3.5.0,M10.5.0/3", getenv("TZ")); // default zone
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_str("time.tz", "Asia/Tokyo"));
    TEST_ASSERT_EQUAL_STRING("JST-9", getenv("TZ")); // applied immediately
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_str("time.tz", "Nowhere/Town"));
    TEST_ASSERT_EQUAL_STRING("UTC0", getenv("TZ")); // unknown zone: UTC
    cfg_deinit();
}

void run_time_tests(void)
{
    RUN_TEST(test_table_sorted_and_searchable);
    RUN_TEST(test_dst_europe_berlin);
    RUN_TEST(test_dst_new_york_and_sydney);
    RUN_TEST(test_odd_offsets);
    RUN_TEST(test_time_source);
    RUN_TEST(test_time_zone_follows_setting);
}
