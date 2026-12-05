// SPDX-License-Identifier: GPL-3.0-or-later
// Button gesture recognition: debounce, multi-click, hold, hold-repeat.

#include <stdio.h>

#include "input.h"

static inline bool elapsed(uint32_t now, uint32_t since, uint32_t ms)
{
    return (uint32_t)(now - since) >= ms; // wrap-around safe
}

void input_gesture_init(input_gesture_t *g, input_button_t button, const input_timing_t *timing)
{
    const input_timing_t def = INPUT_TIMING_DEFAULT;
    *g = (input_gesture_t){.timing = timing ? *timing : def, .button = button, .state = G_IDLE};
    if (g->timing.max_clicks == 0) {
        g->timing.max_clicks = 1;
    }
}

static void emit(input_gesture_t *g, input_event_type_t type, uint32_t held, input_event_t *out,
                 int max, int *n)
{
    if (*n < max) {
        out[(*n)++] = (input_event_t){g->button, type, g->clicks, held};
    }
}

int input_gesture_update(input_gesture_t *g, bool pressed, uint32_t now, input_event_t *out,
                         int max)
{
    int n = 0;
    const input_timing_t *t = &g->timing;

    // debounce: accept a level once it has been stable for debounce_ms
    if (pressed != g->raw) {
        g->raw = pressed;
        g->raw_since = now;
    }
    bool edge_down = false, edge_up = false;
    if (g->raw != g->stable && elapsed(now, g->raw_since, t->debounce_ms)) {
        g->stable = g->raw;
        edge_down = g->stable;
        edge_up = !g->stable;
    }

    switch (g->state) {
        case G_IDLE:
            if (edge_down) {
                g->clicks = 1;
                g->down_at = now;
                g->state = G_PRESSED;
            }
            break;
        case G_PRESSED:
            if (edge_up) {
                if (g->clicks >= t->max_clicks) {
                    emit(g, INPUT_EV_CLICK, 0, out, max, &n); // nothing more can follow
                    g->state = G_IDLE;
                } else {
                    g->up_at = now;
                    g->state = G_WAIT_NEXT;
                }
            } else if (elapsed(now, g->down_at, t->long_ms)) {
                emit(g, INPUT_EV_HOLD, now - g->down_at, out, max, &n);
                g->next_repeat = now + t->repeat_ms;
                g->state = G_HOLDING;
            }
            break;
        case G_WAIT_NEXT:
            if (edge_down) {
                g->clicks++;
                g->down_at = now;
                g->state = G_PRESSED;
            } else if (elapsed(now, g->up_at, t->click_gap_ms)) {
                emit(g, INPUT_EV_CLICK, 0, out, max, &n);
                g->state = G_IDLE;
            }
            break;
        case G_HOLDING:
            if (edge_up) {
                emit(g, INPUT_EV_HOLD_END, now - g->down_at, out, max, &n);
                g->state = G_IDLE;
            } else if (t->repeat_ms && (int32_t)(now - g->next_repeat) >= 0) {
                emit(g, INPUT_EV_HOLD_REPEAT, now - g->down_at, out, max, &n);
                g->next_repeat += t->repeat_ms;
            }
            break;
    }
    return n;
}

void input_gesture_set_max_clicks(input_gesture_t *g, uint8_t max_clicks)
{
    g->timing.max_clicks = max_clicks ? max_clicks : 1;
}

uint32_t input_gesture_held_ms(const input_gesture_t *g, uint32_t now)
{
    bool down = g->state == G_PRESSED || g->state == G_HOLDING;
    return down ? now - g->down_at : 0;
}

const char *input_event_str(const input_event_t *ev, char *buf, unsigned size)
{
    static const char *const BTN[] = {"LEFT", "MODE", "RIGHT", "POWER"};
    static const char *const TYPE[] = {"none", "click", "hold", "repeat", "hold-end"};
    snprintf(buf, size, "%s %s x%u", ev->button < INPUT_BTN_COUNT ? BTN[ev->button] : "?",
             ev->type <= INPUT_EV_HOLD_END ? TYPE[ev->type] : "?", ev->clicks);
    return buf;
}
