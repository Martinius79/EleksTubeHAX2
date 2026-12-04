// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the network helpers (components/net/net_backoff.c).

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

void run_net_tests(void)
{
    RUN_TEST(test_backoff_doubles_up_to_a_minute);
    RUN_TEST(test_state_names);
}
