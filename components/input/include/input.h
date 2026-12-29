// SPDX-License-Identifier: GPL-3.0-or-later
// Buttons: gesture recognition (multi-click, hold, hold-repeat) and the GPIO driver.
//
// Gestures per button:
//   CLICK(n)        n quick presses (n = 1..max_clicks), reported when no further press follows
//                   within click_gap_ms - or immediately on the n-th release when n == max_clicks
//   HOLD(n)         the n-th press is held for long_ms (n - 1 quick clicks before it)
//   HOLD_REPEAT(n)  every repeat_ms while still held (fast value changes)
//   HOLD_END(n)     released after a hold; held_ms = total press time
// With one button (IPSTube) this gives e.g. click / double / triple click, hold, click+hold.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "board.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    INPUT_BTN_LEFT,
    INPUT_BTN_MODE, // the only button on one-button boards
    INPUT_BTN_RIGHT,
    INPUT_BTN_POWER,
    INPUT_BTN_COUNT,
} input_button_t;

typedef enum {
    INPUT_EV_NONE,
    INPUT_EV_CLICK,
    INPUT_EV_HOLD,
    INPUT_EV_HOLD_REPEAT,
    INPUT_EV_HOLD_END,
} input_event_type_t;

typedef struct {
    input_button_t button;
    input_event_type_t type;
    uint8_t clicks;   // CLICK: number of clicks; HOLD*: number of the press that is held
    uint32_t held_ms; // HOLD_REPEAT / HOLD_END: time since the press began
} input_event_t;

typedef struct {
    uint16_t debounce_ms;  // a level must be stable this long to count
    uint16_t click_gap_ms; // max pause between clicks of one multi-click
    uint16_t long_ms;      // press duration that becomes a hold
    uint16_t repeat_ms;    // HOLD_REPEAT interval
    uint8_t max_clicks;    // highest click count (reported without waiting for the gap)
} input_timing_t;

#define INPUT_TIMING_DEFAULT                                                                       \
    {.debounce_ms = 25, .click_gap_ms = 320, .long_ms = 700, .repeat_ms = 150, .max_clicks = 3}

// --- gesture recognition (pure logic, host-tested) -------------------------------------------

typedef struct {
    input_timing_t timing;
    input_button_t button;
    // debouncer
    bool raw, stable;
    uint32_t raw_since;
    // gesture state
    enum { G_IDLE, G_PRESSED, G_WAIT_NEXT, G_HOLDING } state;
    uint8_t clicks;
    uint32_t down_at, up_at, next_repeat;
} input_gesture_t;

void input_gesture_init(input_gesture_t *g, input_button_t button, const input_timing_t *timing);

/**
 * Feed the raw button level (true = pressed) at time now_ms (any monotonic ms counter, called
 * every few ms). Writes up to `max` events to `out`, returns how many.
 */
int input_gesture_update(input_gesture_t *g, bool pressed, uint32_t now_ms, input_event_t *out,
                         int max);

/** Change the highest click count at runtime (1: a click is reported at once on release). */
void input_gesture_set_max_clicks(input_gesture_t *g, uint8_t max_clicks);

/** How long the button has been held in the current press at now_ms, 0 if it is not pressed. */
uint32_t input_gesture_held_ms(const input_gesture_t *g, uint32_t now_ms);

/** Short text for an event, e.g. "MODE click x2", "MODE hold x1" (for logs and tests). */
const char *input_event_str(const input_event_t *ev, char *buf, unsigned size);

// --- sensors instead of buttons (pure logic, host-tested) ------------------------------------

/** Capacitive touch pad (DEsign rings): pressed while the reading drops well below its idle
 *  baseline; the baseline follows slow drift while the pad is not touched. */
typedef struct {
    uint32_t baseline; // 0 until the first reading
    bool pressed;
} input_touch_t;

/** Feed one reading, returns whether the pad is touched. */
bool input_touch_update(input_touch_t *t, uint32_t value);

/** APDS-9960 gesture directions (as the SparkFun library names them). */
typedef enum {
    INPUT_SWIPE_NONE,
    INPUT_SWIPE_UP,
    INPUT_SWIPE_DOWN,
    INPUT_SWIPE_LEFT,
    INPUT_SWIPE_RIGHT,
} input_swipe_t;

/** One APDS-9960 FIFO dataset: photodiode counts up, down, left, right. */
typedef struct {
    uint8_t u, d, l, r;
} input_swipe_sample_t;

/**
 * Direction of a swipe from the FIFO datasets of one gesture (SparkFun algorithm: compare the
 * up/down and left/right ratios of the first and the last dataset above the noise threshold).
 */
input_swipe_t input_swipe_decode(const input_swipe_sample_t *samples, size_t n);

/** Button a swipe acts as (v1 mapping of the NovelLife SE), INPUT_BTN_COUNT for none. */
input_button_t input_swipe_button(input_swipe_t swipe);

// --- driver (chips) --------------------------------------------------------------------------

typedef void (*input_handler_t)(const input_event_t *ev, void *arg);

/**
 * Poll the board's buttons (active low), touch pads or gesture sensor and call `handler` from the
 * input task. Touch pads (left / right ring): click = LEFT / RIGHT click, hold right = MODE hold
 * (menu, OK), hold left = POWER click (back). Swipes become clicks of the mapped button.
 */
esp_err_t input_start(const board_profile_t *board, const input_timing_t *timing,
                      input_handler_t handler, void *arg);

/** Set the highest click count of all buttons (takes effect between gestures). */
void input_set_max_clicks(uint8_t max_clicks);

/** How long `button` has been held in the current press, 0 if it is not pressed. */
uint32_t input_held_ms(input_button_t button);

#ifdef __cplusplus
}
#endif
