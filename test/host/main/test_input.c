// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the button gesture recognition (components/input/gesture.c).

#include <stdio.h>
#include <string.h>

#include "input.h"
#include "test_groups.h"
#include "unity.h"

#define STEP_MS 5

typedef struct {
    bool pressed;
    uint32_t ms;
} seg_t;

static char log_buf[512];
static uint32_t first_event_at;

/** Play segments (level, duration) starting at `start`; returns the events as text. */
static const char *play(const seg_t *segs, int count, uint32_t start, const input_timing_t *t)
{
    input_gesture_t g;
    input_gesture_init(&g, INPUT_BTN_MODE, t);
    log_buf[0] = '\0';
    first_event_at = 0;
    uint32_t now = start;
    for (int i = 0; i < count; i++) {
        for (uint32_t e = 0; e < segs[i].ms; e += STEP_MS, now += STEP_MS) {
            input_event_t ev[4];
            int n = input_gesture_update(&g, segs[i].pressed, now, ev, 4);
            for (int k = 0; k < n; k++) {
                char text[32];
                if (!log_buf[0]) {
                    first_event_at = now - start;
                }
                if (log_buf[0]) {
                    strcat(log_buf, ", ");
                }
                strcat(log_buf, input_event_str(&ev[k], text, sizeof(text)));
                if (ev[k].type == INPUT_EV_HOLD_END) {
                    snprintf(text, sizeof(text), " (%lums)", (unsigned long)ev[k].held_ms);
                    strcat(log_buf, text);
                }
            }
        }
    }
    return log_buf;
}

#define DOWN(ms) {true, (ms)}
#define UP(ms)   {false, (ms)}

static void test_single_click_after_gap(void)
{
    const seg_t s[] = {UP(50), DOWN(80), UP(600)};
    TEST_ASSERT_EQUAL_STRING("MODE click x1", play(s, 3, 1000, NULL));
    // reported once the click gap (320 ms) after the release has passed, not earlier
    TEST_ASSERT_GREATER_OR_EQUAL(50 + 80 + 320, first_event_at);
    TEST_ASSERT_LESS_THAN(50 + 80 + 320 + 60, first_event_at);
}

static void test_double_click(void)
{
    const seg_t s[] = {UP(50), DOWN(80), UP(120), DOWN(80), UP(600)};
    TEST_ASSERT_EQUAL_STRING("MODE click x2", play(s, 5, 0, NULL));
}

static void test_triple_click_is_reported_immediately(void)
{
    const seg_t s[] = {UP(50), DOWN(70), UP(100), DOWN(70), UP(100), DOWN(70), UP(600)};
    TEST_ASSERT_EQUAL_STRING("MODE click x3", play(s, 7, 0, NULL));
    // max_clicks reached: no waiting for the gap, only the debounce delay after release
    TEST_ASSERT_LESS_THAN(50 + 70 * 3 + 100 * 2 + 60, first_event_at);
}

static void test_fourth_click_starts_a_new_gesture(void)
{
    const seg_t s[] = {UP(50),   DOWN(70), UP(100),  DOWN(70), UP(100),
                       DOWN(70), UP(100),  DOWN(70), UP(600)};
    TEST_ASSERT_EQUAL_STRING("MODE click x3, MODE click x1", play(s, 9, 0, NULL));
}

static void test_slow_clicks_are_separate(void)
{
    const seg_t s[] = {UP(50), DOWN(80), UP(500), DOWN(80), UP(600)};
    TEST_ASSERT_EQUAL_STRING("MODE click x1, MODE click x1", play(s, 5, 0, NULL));
}

static void test_hold_with_repeat_and_end(void)
{
    const seg_t s[] = {UP(50), DOWN(1100), UP(400)};
    // hold at 700 ms, repeats every 150 ms (850, 1000), then the end with the press duration
    TEST_ASSERT_EQUAL_STRING(
        "MODE hold x1, MODE repeat x1, MODE repeat x1, MODE hold-end x1 (1100ms)",
        play(s, 3, 0, NULL));
}

static void test_click_then_hold(void)
{
    const seg_t s[] = {UP(50), DOWN(80), UP(120), DOWN(800), UP(400)};
    TEST_ASSERT_EQUAL_STRING("MODE hold x2, MODE hold-end x2 (800ms)", play(s, 5, 0, NULL));
}

static void test_contact_bounce_and_glitches(void)
{
    // bouncing contact on press and release (5-10 ms flicker) still gives one clean click
    const seg_t bounce[] = {UP(50),    DOWN(5), UP(5),   DOWN(10), UP(5),
                            DOWN(100), UP(5),   DOWN(5), UP(600)};
    TEST_ASSERT_EQUAL_STRING("MODE click x1", play(bounce, 9, 0, NULL));
    // a 15 ms spike (shorter than the 25 ms debounce) is ignored
    const seg_t spike[] = {UP(50), DOWN(15), UP(600)};
    TEST_ASSERT_EQUAL_STRING("", play(spike, 3, 0, NULL));
}

static void test_timer_wrap_around(void)
{
    const seg_t s[] = {UP(50), DOWN(80), UP(120), DOWN(80), UP(600)};
    TEST_ASSERT_EQUAL_STRING("MODE click x2", play(s, 5, UINT32_MAX - 200, NULL));
}

static void test_custom_timing(void)
{
    input_timing_t t = INPUT_TIMING_DEFAULT;
    t.max_clicks = 5;
    t.repeat_ms = 0; // no repeats
    const seg_t s[] = {UP(50),  DOWN(60), UP(100), DOWN(60),  UP(100), DOWN(60),
                       UP(100), DOWN(60), UP(600), DOWN(900), UP(100)};
    TEST_ASSERT_EQUAL_STRING("MODE click x4, MODE hold x1, MODE hold-end x1 (900ms)",
                             play(s, 11, 0, &t));
}

static void test_one_click_mode_and_held_time(void)
{
    input_gesture_t g;
    input_gesture_init(&g, INPUT_BTN_MODE, NULL);
    input_gesture_set_max_clicks(&g, 1);
    input_event_t ev[4];
    uint32_t now = 0;
    int n = 0;
    for (; now < 100; now += STEP_MS) { // press for 100 ms
        n += input_gesture_update(&g, true, now, ev, 4);
    }
    TEST_ASSERT_EQUAL(0, n);
    TEST_ASSERT_UINT32_WITHIN(10, 75, input_gesture_held_ms(&g, now)); // minus the debounce
    for (; now < 140; now += STEP_MS) {
        n += input_gesture_update(&g, false, now, ev, 4);
    }
    TEST_ASSERT_EQUAL(1, n); // reported on release, no waiting for a second click
    TEST_ASSERT_EQUAL(INPUT_EV_CLICK, ev[0].type);
    TEST_ASSERT_EQUAL(0, input_gesture_held_ms(&g, now));
    input_gesture_set_max_clicks(&g, 0); // 0 is treated as 1
    TEST_ASSERT_EQUAL(1, g.timing.max_clicks);
}

static void test_touch_pad(void)
{
    input_touch_t t = {0};
    TEST_ASSERT_FALSE(input_touch_update(&t, 400));
    TEST_ASSERT_FALSE(input_touch_update(&t, 390)); // noise
    TEST_ASSERT_TRUE(input_touch_update(&t, 60));   // touched
    TEST_ASSERT_TRUE(input_touch_update(&t, 320));  // between the thresholds: still touched
    TEST_ASSERT_FALSE(input_touch_update(&t, 395)); // released
    for (int i = 0; i < 200; i++) {                 // slow drift upwards is followed
        input_touch_update(&t, 600);
    }
    TEST_ASSERT_TRUE(t.baseline > 550);
    TEST_ASSERT_TRUE(input_touch_update(&t, 380)); // now a press relative to the new baseline
}

static void test_swipes(void)
{
    // direction names as the SparkFun library reports them (v1 maps those to buttons): the up
    // ratio falling from the first to the last dataset is "up"
    const input_swipe_sample_t up[] = {
        {5, 5, 5, 5}, {80, 20, 50, 50}, {60, 40, 50, 50}, {20, 80, 50, 50}, {3, 3, 3, 3}};
    TEST_ASSERT_EQUAL(INPUT_SWIPE_UP, input_swipe_decode(up, 5));
    const input_swipe_sample_t down[] = {{20, 80, 50, 50}, {80, 20, 50, 50}};
    TEST_ASSERT_EQUAL(INPUT_SWIPE_DOWN, input_swipe_decode(down, 2));
    const input_swipe_sample_t left[] = {{50, 50, 80, 20}, {50, 50, 20, 80}};
    TEST_ASSERT_EQUAL(INPUT_SWIPE_LEFT, input_swipe_decode(left, 2));
    const input_swipe_sample_t right[] = {{50, 50, 20, 80}, {50, 50, 80, 20}};
    TEST_ASSERT_EQUAL(INPUT_SWIPE_RIGHT, input_swipe_decode(right, 2));
    const input_swipe_sample_t still[] = {{50, 50, 50, 50}, {52, 48, 50, 50}};
    TEST_ASSERT_EQUAL(INPUT_SWIPE_NONE, input_swipe_decode(still, 2));
    TEST_ASSERT_EQUAL(INPUT_SWIPE_NONE, input_swipe_decode(up, 2)); // one dataset above noise
    // diagonal: the stronger axis wins
    const input_swipe_sample_t diag[] = {{85, 15, 70, 30}, {15, 85, 30, 70}};
    TEST_ASSERT_EQUAL(INPUT_SWIPE_UP, input_swipe_decode(diag, 2));
    TEST_ASSERT_EQUAL(INPUT_BTN_LEFT, input_swipe_button(INPUT_SWIPE_UP));
    TEST_ASSERT_EQUAL(INPUT_BTN_MODE, input_swipe_button(INPUT_SWIPE_RIGHT));
    TEST_ASSERT_EQUAL(INPUT_BTN_COUNT, input_swipe_button(INPUT_SWIPE_NONE));
}

void run_input_tests(void)
{
    RUN_TEST(test_one_click_mode_and_held_time);
    RUN_TEST(test_single_click_after_gap);
    RUN_TEST(test_double_click);
    RUN_TEST(test_triple_click_is_reported_immediately);
    RUN_TEST(test_fourth_click_starts_a_new_gesture);
    RUN_TEST(test_slow_clicks_are_separate);
    RUN_TEST(test_hold_with_repeat_and_end);
    RUN_TEST(test_click_then_hold);
    RUN_TEST(test_contact_bounce_and_glitches);
    RUN_TEST(test_timer_wrap_around);
    RUN_TEST(test_custom_timing);
    RUN_TEST(test_touch_pad);
    RUN_TEST(test_swipes);
}
