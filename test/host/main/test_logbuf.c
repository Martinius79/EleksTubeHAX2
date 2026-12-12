// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the remote log (components/logbuf/logbuf_core.c).

#include <stdio.h>
#include <string.h>

#include "logbuf.h"
#include "test_groups.h"
#include "unity.h"

static logbuf_ring_t s_r;

static void add(const char *text)
{
    logbuf_ring_write(&s_r, text, strlen(text));
}

static void fresh(void)
{
    memset(&s_r, 0xA5, sizeof(s_r)); // RTC memory after a power loss
    TEST_ASSERT_FALSE(logbuf_ring_init(&s_r));
}

static void test_survives_a_restart(void)
{
    fresh();
    add("I (1) a: one\n");
    TEST_ASSERT_TRUE(logbuf_ring_init(&s_r));
    add("I (2) a: two\n");
    char out[64] = "";
    uint32_t pos = 0;
    size_t n = logbuf_ring_read(&s_r, &pos, out, sizeof(out) - 1);
    out[n] = '\0';
    TEST_ASSERT_EQUAL_STRING("I (1) a: one\nI (2) a: two\n", out);
    TEST_ASSERT_EQUAL(0, logbuf_ring_read(&s_r, &pos, out, sizeof(out)));
    s_r.sent = s_r.head + 1; // damaged
    TEST_ASSERT_FALSE(logbuf_ring_init(&s_r));
}

static void test_overwritten_text_starts_at_a_line(void)
{
    fresh();
    char line[32];
    for (int i = 0; i < 2000; i++) {
        snprintf(line, sizeof(line), "I (%d) x: line\n", i);
        add(line);
    }
    static char out[LOGBUF_SIZE + 1];
    uint32_t pos = 0;
    size_t n = 0, got;
    while ((got = logbuf_ring_read(&s_r, &pos, out + n, 100)) > 0) { // in pieces, as the API does
        n += got;
        TEST_ASSERT_LESS_OR_EQUAL(LOGBUF_SIZE, n);
    }
    out[n] = '\0';
    TEST_ASSERT_GREATER_THAN(LOGBUF_SIZE - 32, n);
    TEST_ASSERT_EQUAL_STRING_LEN("I (", out, 3);
    TEST_ASSERT_EQUAL_STRING("I (1999) x: line\n", out + n - 17);
}

static void test_lines(void)
{
    fresh();
    add("\n\nfirst\r\nvery long line\npart");
    char out[8];
    uint32_t pos = 0;
    TEST_ASSERT_TRUE(logbuf_ring_line(&s_r, &pos, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("first", out);
    TEST_ASSERT_TRUE(logbuf_ring_line(&s_r, &pos, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("very lo", out);
    TEST_ASSERT_FALSE(logbuf_ring_line(&s_r, &pos, out, sizeof(out)));
    add("ial\n");
    TEST_ASSERT_TRUE(logbuf_ring_line(&s_r, &pos, out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("partial", out);
    TEST_ASSERT_FALSE(logbuf_ring_line(&s_r, &pos, out, sizeof(out)));
}

static void test_target(void)
{
    char host[16];
    uint16_t port = 0;
    TEST_ASSERT_TRUE(logbuf_parse_target("logs.local", host, sizeof(host), &port));
    TEST_ASSERT_EQUAL_STRING("logs.local", host);
    TEST_ASSERT_EQUAL(514, port);
    TEST_ASSERT_TRUE(logbuf_parse_target("192.0.2.7:5514", host, sizeof(host), &port));
    TEST_ASSERT_EQUAL_STRING("192.0.2.7", host);
    TEST_ASSERT_EQUAL(5514, port);
    const char *bad[] = {
        "", ":514", "a:", "a:0", "a:70000", "a:5x", "udp://a", "a b", "name-that-is-too-long"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        TEST_ASSERT_FALSE_MESSAGE(logbuf_parse_target(bad[i], host, sizeof(host), &port), bad[i]);
    }
}

static void test_syslog_format(void)
{
    char out[80];
    logbuf_format_syslog("clock-1", "E (5) net: lost", out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING("<11>1 - clock-1 elekstubehax2 - - - E (5) net: lost", out);
    logbuf_format_syslog("clock-1", "W (5) net: x", out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING_LEN("<12>1 ", out, 6);
    logbuf_format_syslog("clock-1", "==== start", out, sizeof(out));
    TEST_ASSERT_EQUAL_STRING_LEN("<14>1 ", out, 6);
}

void run_logbuf_tests(void)
{
    RUN_TEST(test_survives_a_restart);
    RUN_TEST(test_overwritten_text_starts_at_a_line);
    RUN_TEST(test_lines);
    RUN_TEST(test_target);
    RUN_TEST(test_syslog_format);
}
