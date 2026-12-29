// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the settings menu (components/menu).

#include <string.h>

#include "config.h"
#include "menu.h"
#include "test_groups.h"
#include "unity.h"

static cfg_mem_store_t store;
static cfg_backend_t backend;
static int32_t fake_clock;

static int32_t get_clock(void *ctx)
{
    return fake_clock;
}

static esp_err_t set_clock(void *ctx, int32_t v)
{
    fake_clock = v;
    return ESP_OK;
}

static void info(void *ctx, char *out, size_t size)
{
    strlcpy(out, "v1.2", size);
}

static const char *const FACES[] = {"minimal", "nixie-glow", "neon-outline"};

static const char *face_at(void *ctx, size_t i)
{
    return i < 3 ? FACES[i] : NULL;
}

static const char *const LED_NAMES[] = {"Off", "On", "Rainbow"};

static const menu_item_t LIGHT[] = {
    {.label = "Effect", .kind = MENU_CHOICE, .key = "led.mode", .names = LED_NAMES, .count = 3},
    {.label = "Brightness",
     .kind = MENU_INT,
     .percent = true,
     .key = "led.bright",
     .min = 0,
     .max = 100,
     .step = 10},
};

static const menu_item_t ROOT[] = {
    {.label = "Clock face", .kind = MENU_FACE},
    {.label = "Light", .kind = MENU_SUB, .sub = LIGHT, .count = 2},
    {.label = "24 hours", .kind = MENU_BOOL, .key = "clock.24h"},
    {.label = "Starts", .kind = MENU_TIME, .key = "night.start"},
    {.label = "Set time", .kind = MENU_TIME, .get = get_clock, .set = set_clock},
    {.label = "Version", .kind = MENU_INFO, .info = info},
};

#define ROOT_EXIT 6

static menu_t m;

static void setup(void)
{
    cfg_deinit();
    memset(&store, 0, sizeof(store));
    cfg_backend_mem(&backend, &store);
    TEST_ASSERT_EQUAL(ESP_OK, cfg_init(&backend, NULL, 0, 0));
    menu_env_t env = {.face_at = face_at};
    menu_init(&m, ROOT, sizeof(ROOT) / sizeof(ROOT[0]), &env);
    fake_clock = 7 * 60 + 5;
}

static menu_result_t act(menu_action_t a)
{
    return menu_event(&m, a);
}

static void go_to(size_t index)
{
    while (menu_selected(&m) != index) {
        act(MENU_ACT_NEXT);
    }
}

static void expect_value(size_t i, const char *want)
{
    char v[MENU_VALUE];
    menu_value(&m, i, v);
    TEST_ASSERT_EQUAL_STRING(want, v);
}

static void expect_hint(bool one, const char *l1, const char *l2)
{
    char a[MENU_HINT], b[MENU_HINT], c[MENU_HINT];
    menu_hint(&m, one ? MENU_KEYS_ONE : MENU_KEYS_FOUR, a, b, c);
    TEST_ASSERT_EQUAL_STRING(l1, a);
    TEST_ASSERT_EQUAL_STRING(l2, b);
    TEST_ASSERT_EQUAL_STRING("", c);
}

static int32_t get(const char *key)
{
    int32_t v = -1;
    cfg_get_int(key, &v);
    return v;
}

static void test_buttons_to_actions(void)
{
    input_event_t ev = {.button = INPUT_BTN_MODE, .type = INPUT_EV_CLICK, .clicks = 1};
    TEST_ASSERT_EQUAL(MENU_ACT_NEXT, menu_action(&ev, MENU_KEYS_ONE));
    TEST_ASSERT_EQUAL(MENU_ACT_OK, menu_action(&ev, MENU_KEYS_FOUR));
    ev.type = INPUT_EV_HOLD;
    TEST_ASSERT_EQUAL(MENU_ACT_OK, menu_action(&ev, MENU_KEYS_ONE));
    ev.type = INPUT_EV_HOLD_REPEAT; // a held button does not run through the list
    TEST_ASSERT_EQUAL(MENU_ACT_NONE, menu_action(&ev, MENU_KEYS_ONE));
    ev.type = INPUT_EV_HOLD_END;
    TEST_ASSERT_EQUAL(MENU_ACT_NONE, menu_action(&ev, MENU_KEYS_ONE));
    ev = (input_event_t){.button = INPUT_BTN_LEFT, .type = INPUT_EV_HOLD_REPEAT, .clicks = 1};
    TEST_ASSERT_EQUAL(MENU_ACT_PREV, menu_action(&ev, MENU_KEYS_FOUR));
    ev.button = INPUT_BTN_RIGHT;
    TEST_ASSERT_EQUAL(MENU_ACT_NEXT, menu_action(&ev, MENU_KEYS_FOUR));
    ev = (input_event_t){.button = INPUT_BTN_POWER, .type = INPUT_EV_CLICK, .clicks = 1};
    TEST_ASSERT_EQUAL(MENU_ACT_BACK, menu_action(&ev, MENU_KEYS_FOUR));
}

static void test_three_buttons_hold_mode_to_go_back(void)
{
    input_event_t ev = {.button = INPUT_BTN_MODE, .type = INPUT_EV_CLICK, .clicks = 1};
    TEST_ASSERT_EQUAL(MENU_ACT_OK, menu_action(&ev, MENU_KEYS_THREE));
    ev.type = INPUT_EV_HOLD;
    TEST_ASSERT_EQUAL(MENU_ACT_BACK, menu_action(&ev, MENU_KEYS_THREE));
    ev.type = INPUT_EV_HOLD_REPEAT;
    TEST_ASSERT_EQUAL(MENU_ACT_NONE, menu_action(&ev, MENU_KEYS_THREE));
    ev = (input_event_t){.button = INPUT_BTN_RIGHT, .type = INPUT_EV_CLICK, .clicks = 1};
    TEST_ASSERT_EQUAL(MENU_ACT_NEXT, menu_action(&ev, MENU_KEYS_THREE));

    // the BeFunS case: MODE click opens the menu, a second click edits the first entry (the
    // face); holding MODE undoes that and a second hold leaves the menu
    setup();
    char a[MENU_HINT], b[MENU_HINT], c[MENU_HINT];
    menu_hint(&m, MENU_KEYS_THREE, a, b, c);
    TEST_ASSERT_EQUAL_STRING("HOLD: EXIT", c);
    act(MENU_ACT_OK);
    TEST_ASSERT_TRUE(menu_choosing_face(&m));
    menu_hint(&m, MENU_KEYS_THREE, a, b, c);
    TEST_ASSERT_EQUAL_STRING("HOLD: UNDO", c);
    ev = (input_event_t){.button = INPUT_BTN_MODE, .type = INPUT_EV_HOLD, .clicks = 1};
    TEST_ASSERT_EQUAL(MENU_STAY, menu_event(&m, menu_action(&ev, MENU_KEYS_THREE)));
    TEST_ASSERT_FALSE(menu_choosing_face(&m));
    TEST_ASSERT_EQUAL(MENU_LEAVE, menu_event(&m, menu_action(&ev, MENU_KEYS_THREE)));
}

static void test_list_wraps_and_ends_with_exit(void)
{
    setup();
    TEST_ASSERT_EQUAL(7, menu_entries(&m));
    TEST_ASSERT_EQUAL_STRING("Menu", menu_title(&m));
    act(MENU_ACT_PREV); // previous from the first = Exit
    TEST_ASSERT_EQUAL(ROOT_EXIT, menu_selected(&m));
    TEST_ASSERT_EQUAL_STRING("Exit", menu_label(&m, ROOT_EXIT));
    TEST_ASSERT_NULL(menu_item_at(&m, ROOT_EXIT));
    expect_hint(true, "CLICK: NEXT", "HOLD: EXIT");
    TEST_ASSERT_TRUE(menu_can_ok(&m));
    act(MENU_ACT_NEXT);
    TEST_ASSERT_EQUAL(0, menu_selected(&m));
    go_to(ROOT_EXIT);
    TEST_ASSERT_EQUAL(MENU_LEAVE, act(MENU_ACT_OK));
    setup();
    TEST_ASSERT_EQUAL(MENU_LEAVE, act(MENU_ACT_BACK));
}

static void test_submenu_open_and_back(void)
{
    setup();
    go_to(1);
    expect_value(1, "");
    expect_hint(true, "CLICK: NEXT", "HOLD: OPEN");
    act(MENU_ACT_OK);
    TEST_ASSERT_EQUAL_STRING("Light", menu_title(&m));
    TEST_ASSERT_EQUAL(3, menu_entries(&m));
    TEST_ASSERT_EQUAL_STRING("Back", menu_label(&m, 2));
    go_to(2);
    TEST_ASSERT_EQUAL(MENU_STAY, act(MENU_ACT_OK)); // Back
    TEST_ASSERT_EQUAL_STRING("Menu", menu_title(&m));
    TEST_ASSERT_EQUAL(1, menu_selected(&m)); // the position is kept
    act(MENU_ACT_OK);
    TEST_ASSERT_EQUAL(MENU_STAY, act(MENU_ACT_BACK)); // the BACK button goes up as well
    TEST_ASSERT_EQUAL(0, m.depth);
}

static void test_percent_value_steps_and_wraps(void)
{
    setup();
    go_to(1);
    act(MENU_ACT_OK);
    go_to(1);
    expect_value(1, "50%"); // 128 of 255
    act(MENU_ACT_OK);
    TEST_ASSERT_TRUE(m.editing);
    expect_hint(true, "CLICK: NEXT", "HOLD: SAVE");
    act(MENU_ACT_NEXT); // onto the grid
    expect_value(1, "60%");
    TEST_ASSERT_EQUAL(153, get("led.bright"));
    for (int i = 0; i < 4; i++) {
        act(MENU_ACT_NEXT);
    }
    expect_value(1, "100%");
    TEST_ASSERT_EQUAL(255, get("led.bright"));
    act(MENU_ACT_NEXT); // wraps to the minimum
    expect_value(1, "0%");
    act(MENU_ACT_PREV);
    expect_value(1, "100%");
    act(MENU_ACT_PREV);
    expect_value(1, "90%");
    act(MENU_ACT_OK);
    TEST_ASSERT_FALSE(m.editing);
    TEST_ASSERT_EQUAL(230, get("led.bright"));
}

static void test_back_and_cancel_restore_the_old_value(void)
{
    setup();
    go_to(1);
    act(MENU_ACT_OK);
    act(MENU_ACT_OK); // Effect
    act(MENU_ACT_NEXT);
    expect_value(0, "Rainbow");
    act(MENU_ACT_BACK);
    TEST_ASSERT_FALSE(m.editing);
    TEST_ASSERT_EQUAL(1, get("led.mode"));
    act(MENU_ACT_OK);
    act(MENU_ACT_NEXT);
    act(MENU_ACT_NEXT);
    expect_value(0, "Off"); // wraps
    menu_cancel(&m);
    TEST_ASSERT_EQUAL(1, get("led.mode"));
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_int("led.mode", 4)); // not in the list: shown as "Custom"
    expect_value(0, "Custom");
}

static void test_bool_toggles_on_ok(void)
{
    setup();
    go_to(2);
    expect_value(2, "On");
    expect_hint(true, "CLICK: NEXT", "HOLD: OFF");
    act(MENU_ACT_OK);
    TEST_ASSERT_FALSE(m.editing);
    expect_value(2, "Off");
    expect_hint(false, "< > MOVE", "MODE: ON");
}

static void test_face_live_and_restored(void)
{
    setup();
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_str("clock.face", "minimal")); // default is nixie-glow
    act(MENU_ACT_OK);
    TEST_ASSERT_TRUE(menu_choosing_face(&m));
    act(MENU_ACT_NEXT);
    expect_value(0, "nixie-glow");
    act(MENU_ACT_PREV);
    act(MENU_ACT_PREV); // wraps backwards
    expect_value(0, "neon-outline");
    act(MENU_ACT_BACK);
    expect_value(0, "minimal");
    act(MENU_ACT_OK);
    act(MENU_ACT_NEXT);
    act(MENU_ACT_OK);
    TEST_ASSERT_FALSE(menu_choosing_face(&m));
    expect_value(0, "nixie-glow");
}

static void test_time_is_edited_field_by_field(void)
{
    setup();
    go_to(3);
    expect_value(3, "22:00");
    TEST_ASSERT_EQUAL(-1, menu_time_field(&m));
    act(MENU_ACT_OK);
    TEST_ASSERT_EQUAL(0, menu_time_field(&m));
    size_t start, len;
    TEST_ASSERT_TRUE(menu_edit_span(&m, &start, &len));
    TEST_ASSERT_EQUAL(0, start);
    TEST_ASSERT_EQUAL(2, len);
    act(MENU_ACT_NEXT);
    act(MENU_ACT_NEXT); // hours wrap: 22 -> 23 -> 0
    expect_value(3, "00:00");
    expect_hint(true, "CLICK: NEXT", "HOLD: NEXT");
    act(MENU_ACT_OK);
    menu_edit_span(&m, &start, &len);
    TEST_ASSERT_EQUAL(3, start);
    act(MENU_ACT_PREV); // tens of minutes wrap: 0 -> 5
    act(MENU_ACT_OK);
    TEST_ASSERT_EQUAL(4, (menu_edit_span(&m, &start, &len), start));
    TEST_ASSERT_EQUAL(2, menu_time_field(&m));
    act(MENU_ACT_NEXT);
    expect_value(3, "00:51");
    TEST_ASSERT_EQUAL(22 * 60, get("night.start")); // nothing is set before the last OK
    act(MENU_ACT_OK);
    TEST_ASSERT_FALSE(m.editing);
    TEST_ASSERT_EQUAL(51, get("night.start"));
    // the clock time through accessors; BACK steps back a field, then cancels
    go_to(4);
    expect_value(4, "07:05");
    act(MENU_ACT_OK);
    act(MENU_ACT_OK);
    act(MENU_ACT_BACK);
    TEST_ASSERT_TRUE(m.editing);
    act(MENU_ACT_BACK);
    TEST_ASSERT_FALSE(m.editing);
    TEST_ASSERT_EQUAL(7 * 60 + 5, fake_clock);
    act(MENU_ACT_OK);
    act(MENU_ACT_NEXT); // 08:05
    act(MENU_ACT_OK);
    act(MENU_ACT_OK);
    act(MENU_ACT_OK);
    TEST_ASSERT_EQUAL(8 * 60 + 5, fake_clock);
}

static void test_info_is_read_only(void)
{
    setup();
    go_to(5);
    expect_value(5, "v1.2");
    expect_hint(true, "CLICK: NEXT", "");
    TEST_ASSERT_FALSE(menu_can_ok(&m)); // no hold progress either
    act(MENU_ACT_OK);
    TEST_ASSERT_FALSE(m.editing);
    TEST_ASSERT_FALSE(menu_edit_span(&m, &(size_t){0}, &(size_t){0}));
}

void run_menu_tests(void)
{
    RUN_TEST(test_buttons_to_actions);
    RUN_TEST(test_three_buttons_hold_mode_to_go_back);
    RUN_TEST(test_list_wraps_and_ends_with_exit);
    RUN_TEST(test_submenu_open_and_back);
    RUN_TEST(test_percent_value_steps_and_wraps);
    RUN_TEST(test_back_and_cancel_restore_the_old_value);
    RUN_TEST(test_bool_toggles_on_ok);
    RUN_TEST(test_face_live_and_restored);
    RUN_TEST(test_time_is_edited_field_by_field);
    RUN_TEST(test_info_is_read_only);
}
