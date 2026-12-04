// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the network helpers (components/net/net_backoff.c).

#include <string.h>

#include "net.h"
#include "test_groups.h"
#include "unity.h"

static void test_backoff_doubles_up_to_a_minute(void)
{
    TEST_ASSERT_EQUAL_UINT32(1000, net_backoff_ms(0));
    TEST_ASSERT_EQUAL_UINT32(2000, net_backoff_ms(1));
    TEST_ASSERT_EQUAL_UINT32(4000, net_backoff_ms(2));
    TEST_ASSERT_EQUAL_UINT32(32000, net_backoff_ms(5));
    TEST_ASSERT_EQUAL_UINT32(60000, net_backoff_ms(6));
    TEST_ASSERT_EQUAL_UINT32(60000, net_backoff_ms(1000000)); // no overflow
}

static void test_state_names(void)
{
    TEST_ASSERT_EQUAL_STRING("off", net_state_name(NET_OFF));
    TEST_ASSERT_EQUAL_STRING("not set up", net_state_name(NET_NO_CONFIG));
    TEST_ASSERT_EQUAL_STRING("connecting", net_state_name(NET_CONNECTING));
    TEST_ASSERT_EQUAL_STRING("connected", net_state_name(NET_CONNECTED));
}

static void test_setup_network_rule(void)
{
    TEST_ASSERT_FALSE(net_ap_wanted(NET_AP_NEVER, true, NET_NO_CONFIG, 0));
    TEST_ASSERT_TRUE(net_ap_wanted(NET_AP_ALWAYS, true, NET_CONNECTED, 0));
    TEST_ASSERT_TRUE(net_ap_wanted(NET_AP_AUTO, true, NET_NO_CONFIG, 0)); // at once
    TEST_ASSERT_FALSE(net_ap_wanted(NET_AP_AUTO, true, NET_CONNECTING, NET_AP_AFTER_MS - 1));
    TEST_ASSERT_TRUE(net_ap_wanted(NET_AP_AUTO, true, NET_CONNECTING, NET_AP_AFTER_MS));
    TEST_ASSERT_FALSE(net_ap_wanted(NET_AP_AUTO, true, NET_CONNECTED, 10 * NET_AP_AFTER_MS));
    TEST_ASSERT_FALSE(net_ap_wanted(NET_AP_AUTO, false, NET_OFF, 10 * NET_AP_AFTER_MS));
}

/** Query for `name` (dotted) with type `qtype`, class IN, id 0x1234, RD set. */
static size_t make_query(uint8_t *q, const char *name, uint16_t qtype)
{
    const uint8_t hdr[12] = {0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0};
    memcpy(q, hdr, 12);
    size_t n = 12;
    while (*name) {
        const char *dot = strchr(name, '.');
        size_t len = dot ? (size_t)(dot - name) : strlen(name);
        q[n++] = (uint8_t)len;
        memcpy(q + n, name, len);
        n += len;
        name += len + (dot ? 1 : 0);
    }
    q[n++] = 0;
    q[n++] = (uint8_t)(qtype >> 8);
    q[n++] = (uint8_t)qtype;
    q[n++] = 0;
    q[n++] = 1;
    return n;
}

static void test_dns_answers_every_name_with_the_clock(void)
{
    const uint8_t ip[4] = {192, 168, 4, 1};
    uint8_t q[128], a[160];
    size_t n = make_query(q, "connectivitycheck.gstatic.com", 1);
    int len = net_dns_answer(q, n, ip, a, sizeof(a));
    TEST_ASSERT_EQUAL((int)n + 16, len);
    TEST_ASSERT_EQUAL_HEX8(0x12, a[0]); // same id
    TEST_ASSERT_EQUAL_HEX8(0x34, a[1]);
    TEST_ASSERT_EQUAL_HEX8(0x85, a[2]); // response, authoritative, RD kept
    TEST_ASSERT_EQUAL_HEX8(0x80, a[3]);
    TEST_ASSERT_EQUAL(1, a[7]);                       // one answer
    TEST_ASSERT_EQUAL_MEMORY(q + 12, a + 12, n - 12); // question copied
    TEST_ASSERT_EQUAL_HEX8(0xC0, a[n]);               // name pointer
    TEST_ASSERT_EQUAL_MEMORY(ip, a + n + 12, 4);

    n = make_query(q, "example.com", 28); // AAAA: empty answer
    len = net_dns_answer(q, n, ip, a, sizeof(a));
    TEST_ASSERT_EQUAL((int)n, len);
    TEST_ASSERT_EQUAL(0, a[7]);
}

static void test_dns_rejects_bad_packets(void)
{
    const uint8_t ip[4] = {192, 168, 4, 1};
    uint8_t q[128], a[160];
    size_t n = make_query(q, "a.b", 1);
    TEST_ASSERT_EQUAL(-1, net_dns_answer(q, 11, ip, a, sizeof(a)));    // short
    TEST_ASSERT_EQUAL(-1, net_dns_answer(q, n - 1, ip, a, sizeof(a))); // cut question
    TEST_ASSERT_EQUAL(-1, net_dns_answer(q, n, ip, a, n));             // no room
    q[2] |= 0x80;                                                      // a response
    TEST_ASSERT_EQUAL(-1, net_dns_answer(q, n, ip, a, sizeof(a)));
    n = make_query(q, "a.b", 1);
    q[5] = 2; // two questions
    TEST_ASSERT_EQUAL(-1, net_dns_answer(q, n, ip, a, sizeof(a)));
    n = make_query(q, "a.b", 1);
    q[12] = 0xC0; // compressed name
    TEST_ASSERT_EQUAL(-1, net_dns_answer(q, n, ip, a, sizeof(a)));
}

void run_net_tests(void)
{
    RUN_TEST(test_backoff_doubles_up_to_a_minute);
    RUN_TEST(test_state_names);
    RUN_TEST(test_setup_network_rule);
    RUN_TEST(test_dns_answers_every_name_with_the_clock);
    RUN_TEST(test_dns_rejects_bad_packets);
}
