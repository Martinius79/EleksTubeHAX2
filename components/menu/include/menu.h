// SPDX-License-Identifier: GPL-3.0-or-later
// On-device settings menu (pure logic, host-tested): items, navigation with button gestures and
// the text of the two display rows. Values are written to the settings at once.
//
// Gestures (one button, also usable with more buttons):
//   list:    click = next item, double click = previous, hold = edit, triple click = leave
//   editing: click = +1, double click = -1, hold = fast +, click + hold = fast -,
//            triple click = back to the list

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "input.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MENU_TEXT 6 // characters per row

typedef enum {
    MENU_BOOL,   // ON / OFF
    MENU_INT,    // number
    MENU_TIME,   // minutes after midnight, shown as HH:MM, wraps around
    MENU_CHOICE, // one of `names` (stored as `values[i]`, or i without values)
    MENU_FACE,   // clock face name (string setting), options from menu_env_t
    MENU_EXIT,   // hold leaves the menu
} menu_kind_t;

typedef struct {
    const char *label; // at most MENU_TEXT characters, upper case
    menu_kind_t kind;
    const char *key; // settings key; NULL: use get/set below
    int32_t min, max;
    int16_t step, fast; // change per click / per hold repeat
    bool wrap;          // max + step continues at min (and the other way round)
    const char *const *names;
    const int32_t *values;
    uint8_t count;
    int32_t (*get)(void *ctx); // values that are no plain setting (e.g. the clock time)
    esp_err_t (*set)(void *ctx, int32_t value);
} menu_item_t;

typedef struct {
    void *ctx;
    /** Name of the i-th available face, NULL after the last one (MENU_FACE). */
    const char *(*face_at)(void *ctx, size_t index);
} menu_env_t;

typedef struct {
    const menu_item_t *items;
    size_t count;
    menu_env_t env;
    size_t index;
    bool editing;
    uint16_t repeats; // hold repeats in a row (acceleration)
} menu_t;

typedef enum {
    MENU_STAY,
    MENU_LEAVE,
} menu_result_t;

void menu_init(menu_t *m, const menu_item_t *items, size_t count, const menu_env_t *env);

/** Handle a button gesture. */
menu_result_t menu_event(menu_t *m, const input_event_t *ev);

/** Text of the two rows (MENU_TEXT characters + NUL each). */
void menu_text(const menu_t *m, char label[MENU_TEXT + 1], char value[MENU_TEXT + 1]);

#ifdef __cplusplus
}
#endif
