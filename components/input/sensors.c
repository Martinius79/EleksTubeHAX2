// SPDX-License-Identifier: GPL-3.0-or-later
// Touch pads and swipes as buttons (pure logic), see input.h.

#include <stdlib.h>

#include "input.h"

// touch: a touch pulls the reading of the DEsign rings from ~40-50 down to ~5 (v1 measurement
// with touchRead()); press below 70 %, release above 85 % of the idle baseline
#define TOUCH_PRESS_PCT   70
#define TOUCH_RELEASE_PCT 85

bool input_touch_update(input_touch_t *t, uint32_t value)
{
    if (t->baseline == 0) {
        t->baseline = value ? value : 1;
    }
    uint64_t v = (uint64_t)value * 100, b = t->baseline;
    if (!t->pressed && v < b * TOUCH_PRESS_PCT) {
        t->pressed = true;
    } else if (t->pressed && v > b * TOUCH_RELEASE_PCT) {
        t->pressed = false;
    }
    if (!t->pressed && v > b * TOUCH_RELEASE_PCT) {
        t->baseline = (uint32_t)((b * 15 + value) / 16); // follow slow drift
    }
    return t->pressed;
}

// swipes: SparkFun APDS-9960 library (GESTURE_THRESHOLD_OUT, GESTURE_SENSITIVITY_1)
#define SWIPE_THRESHOLD   10
#define SWIPE_SENSITIVITY 50

static bool above(const input_swipe_sample_t *s)
{
    return s->u > SWIPE_THRESHOLD && s->d > SWIPE_THRESHOLD && s->l > SWIPE_THRESHOLD &&
           s->r > SWIPE_THRESHOLD;
}

static int ratio(int a, int b)
{
    return a + b ? (a - b) * 100 / (a + b) : 0;
}

input_swipe_t input_swipe_decode(const input_swipe_sample_t *samples, size_t n)
{
    const input_swipe_sample_t *first = NULL, *last = NULL;
    for (size_t i = 0; i < n; i++) {
        if (above(&samples[i])) {
            if (!first) {
                first = &samples[i];
            }
            last = &samples[i];
        }
    }
    if (!first || first == last) {
        return INPUT_SWIPE_NONE;
    }
    int ud = ratio(last->u, last->d) - ratio(first->u, first->d);
    int lr = ratio(last->l, last->r) - ratio(first->l, first->r);
    int ud_count = ud >= SWIPE_SENSITIVITY ? 1 : ud <= -SWIPE_SENSITIVITY ? -1 : 0;
    int lr_count = lr >= SWIPE_SENSITIVITY ? 1 : lr <= -SWIPE_SENSITIVITY ? -1 : 0;
    if (ud_count && lr_count) { // diagonal: the stronger axis wins
        if (abs(ud) > abs(lr)) {
            lr_count = 0;
        } else {
            ud_count = 0;
        }
    }
    if (ud_count) {
        return ud_count < 0 ? INPUT_SWIPE_UP : INPUT_SWIPE_DOWN;
    }
    if (lr_count) {
        return lr_count < 0 ? INPUT_SWIPE_LEFT : INPUT_SWIPE_RIGHT;
    }
    return INPUT_SWIPE_NONE;
}

input_button_t input_swipe_button(input_swipe_t swipe)
{
    switch (swipe) { // v1 (src/main.cpp, HandleGesture)
        case INPUT_SWIPE_UP:
            return INPUT_BTN_LEFT;
        case INPUT_SWIPE_DOWN:
            return INPUT_BTN_RIGHT;
        case INPUT_SWIPE_LEFT:
            return INPUT_BTN_POWER;
        case INPUT_SWIPE_RIGHT:
            return INPUT_BTN_MODE;
        default:
            return INPUT_BTN_COUNT;
    }
}
