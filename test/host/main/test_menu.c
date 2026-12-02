// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the settings menu (components/menu).

#include <string.h>

#include "config.h"
#include "menu.h"
#include "test_groups.h"
#include "unity.h"

static cfg_mem_store_t store;
static cfg_backend_t backend;
static int32_t fake_hour;

static int32_t get_hour(void *ctx)
{
    return fake_hour;
}

static esp_err_t set_hour(void *ctx, int32_t v)
{
    fake_hour = v;
    return ESP_OK;
}

static const char *const FACES[] = {"minimal", "nixie-glow", "neon-outline"};

static const char *face_at(void *ctx, size_t i)
{
    return i < 3 ? FACES[i] : NULL;
}

static const char *const LED_NAMES[] = {"OFF", "ON", "RAINBW"};

static const menu_item_t ITEMS[] = {
    {.label = "FACE", .kind = MENU_FACE},
    {.label = "BRIGHT",
     .kind = MENU_INT,
     .key = "disp.bright",
     .min = 0,
     .max = 255,
     .step = 5,
     .fast = 25},
    {.label = "24H", .kind = MENU_BOOL, .key = "clock.24h"},
    {.label = "LED", .kind = MENU_CHOICE, .key = "led.mode", .names = LED_NAMES, .count = 3},
    {.label = "N FROM",
     .kind = MENU_TIME,
     .key = "night.start",
     .min = 0,
     .max = 1439,
     .step = 15,
     .fast = 60,
     .wrap = true},
    {.label = "HOUR",
     .kind = MENU_INT,
     .min = 0,
     .max = 23,
     .wrap = true,
     .get = get_hour,
     .set = set_hour},
    {.label = "EXIT", .kind = MENU_EXIT},
};

static menu_t m;

static void setup(void)
{
    cfg_deinit();
    memset(&store, 0, sizeof(store));
    cfg_backend_mem(&backend, &store);
    TEST_ASSERT_EQUAL(ESP_OK, cfg_init(&backend, NULL, 0, 0));
    menu_env_t env = {.face_at = face_at};
    menu_init(&m, ITEMS, sizeof(ITEMS) / sizeof(ITEMS[0]), &env);
    fake_hour = 7;
}

static menu_result_t click(int n)
{
    input_event_t ev = {.button = INPUT_BTN_MODE, .type = INPUT_EV_CLICK, .clicks = (uint8_t)n};
    return menu_event(&m, &ev);
}

static menu_result_t hold(int n, input_event_type_t type)
{
    input_event_t ev = {.button = INPUT_BTN_MODE, .type = type, .clicks = (uint8_t)n};
    return menu_event(&m, &ev);
}

static void expect_text(const char *label, const char *value)
{
    char l[MENU_TEXT + 1], v[MENU_TEXT + 1];
    menu_text(&m, l, v);
    TEST_ASSERT_EQUAL_STRING(label, l);
    TEST_ASSERT_EQUAL_STRING(value, v);
}

static int32_t get(const char *key)
{
    int32_t v = -1;
    cfg_get_int(key, &v);
    return v;
}

static void go_to(size_t index)
{
    while (m.index != index) {
        click(1);
    }
}

static void test_navigation_wraps_and_triple_click_leaves(void)
{
    setup();
    expect_text(" FACE ", "MINIMA");
    TEST_ASSERT_EQUAL(MENU_STAY, click(2)); // previous from the first = last
    expect_text(" EXIT ", "      ");
    TEST_ASSERT_EQUAL(MENU_STAY, click(1));
    TEST_ASSERT_EQUAL(0, m.index);
    TEST_ASSERT_EQUAL(MENU_LEAVE, click(3));
    go_to(6);
    TEST_ASSERT_EQUAL(MENU_LEAVE, hold(1, INPUT_EV_HOLD)); // hold on EXIT
}

static void test_edit_number_with_clicks_and_fast_hold(void)
{
    setup();
    go_to(1);
    expect_text("BRIGHT", " 255  ");
    hold(1, INPUT_EV_HOLD);
    TEST_ASSERT_TRUE(m.editing);
    click(2);
    TEST_ASSERT_EQUAL(250, get("disp.bright"));
    click(1);
    click(1); // clamps at max
    TEST_ASSERT_EQUAL(255, get("disp.bright"));
    for (int i = 0; i < 6; i++) { // click + hold: fast down after a few repeats
        hold(2, INPUT_EV_HOLD_REPEAT);
    }
    TEST_ASSERT_EQUAL(255 - 4 * 5 - 2 * 25, get("disp.bright"));
    hold(2, INPUT_EV_HOLD_END);
    hold(2, INPUT_EV_HOLD_REPEAT); // a new hold starts slow again
    TEST_ASSERT_EQUAL(180, get("disp.bright"));
    click(3); // back to the list, not out of the menu
    TEST_ASSERT_FALSE(m.editing);
    TEST_ASSERT_EQUAL(1, m.index);
}

static void test_bool_choice_and_face(void)
{
    setup();
    hold(1, INPUT_EV_HOLD); // face
    click(1);
    expect_text(" FACE ", "NIXIE-");
    click(2);
    click(2); // wraps backwards
    char face[32];
    cfg_get_str("clock.face", face, sizeof(face));
    TEST_ASSERT_EQUAL_STRING("neon-outline", face);
    click(3);
    go_to(2);
    hold(1, INPUT_EV_HOLD);
    expect_text(" 24H  ", "  ON  ");
    click(1);
    expect_text(" 24H  ", " OFF  ");
    click(3);
    go_to(3);
    hold(1, INPUT_EV_HOLD);
    expect_text(" LED  ", "  ON  ");
    click(1);
    expect_text(" LED  ", "RAINBW");
    click(1);
    TEST_ASSERT_EQUAL(0, get("led.mode"));                 // wraps
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_int("led.mode", 4)); // not in the list: shown as "-"
    expect_text(" LED  ", "  -   ");
    click(1);
    TEST_ASSERT_EQUAL(0, get("led.mode"));
}

static void test_time_and_accessor_values_wrap(void)
{
    setup();
    go_to(4);
    expect_text("N FROM", "22:00 ");
    hold(1, INPUT_EV_HOLD);
    for (int i = 0; i < 8; i++) {
        click(1);
    }
    expect_text("N FROM", "00:00 ");
    click(2);
    expect_text("N FROM", "23:45 ");
    click(3);
    go_to(5);
    hold(1, INPUT_EV_HOLD);
    expect_text(" HOUR ", "  7   ");
    click(2);
    TEST_ASSERT_EQUAL(6, fake_hour);
    fake_hour = 23;
    click(1);
    TEST_ASSERT_EQUAL(0, fake_hour);
}

void run_menu_tests(void)
{
    RUN_TEST(test_navigation_wraps_and_triple_click_leaves);
    RUN_TEST(test_edit_number_with_clicks_and_fast_hold);
    RUN_TEST(test_bool_choice_and_face);
    RUN_TEST(test_time_and_accessor_values_wrap);
}
