// SPDX-License-Identifier: GPL-3.0-or-later
// On-device settings menu (pure logic, host-tested): a tree of items, navigation with abstract
// actions and a view model for the renderers (tiles or text strip, see main/ui.c).
//
// Every list ends with a virtual entry: "Back" in a submenu, "Exit" at the top.
//
//   browsing: NEXT / PREV move the selection (wrapping), OK opens a submenu, toggles an on/off
//             item, starts editing a value or runs Back / Exit; BACK goes up one level
//   editing:  NEXT / PREV change the value (wrapping), OK saves it, BACK restores the old one.
//             Values are applied at once (live preview); a time is edited field by field
//             (hours, tens of minutes, minutes) and set on the last OK.
//
// Buttons -> actions (menu_action()):
//   one button:    click = NEXT, hold = OK
//   four buttons:  LEFT = PREV, RIGHT = NEXT (both repeat while held), MODE = OK, POWER = BACK
//   three buttons: as four, but without POWER: MODE click = OK, MODE hold = BACK (BeFunS HG6)

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "input.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MENU_DEPTH 4 // submenu levels

/** The buttons of a board, as far as the menu cares. */
typedef enum {
    MENU_KEYS_FOUR,  // left / mode / right / power (also touch and gesture boards)
    MENU_KEYS_ONE,   // a single button
    MENU_KEYS_THREE, // left / mode / right, no power button
} menu_keys_t;
#define MENU_VALUE 40 // buffer size for a value text
#define MENU_HINT  16 // buffer size for a hint line

typedef enum {
    MENU_SUB,    // opens `sub`
    MENU_BOOL,   // ON / OFF, toggled by OK
    MENU_INT,    // number min..max in steps of `step`; `percent`: stored as 0..255
    MENU_TIME,   // minutes after midnight, shown as HH:MM
    MENU_CHOICE, // one of `names` (stored as `values[i]`, or i without values)
    MENU_FACE,   // clock face name (string setting), options from menu_env_t
    MENU_INFO,   // read-only text from `info`
} menu_kind_t;

typedef struct menu_item menu_item_t;

struct menu_item {
    const char *label; // English, any length (renderers wrap or scroll)
    menu_kind_t kind;
    const char *key; // settings key; NULL: use get/set below
    int32_t min, max;
    int16_t step;
    bool percent; // MENU_INT: min/max/step in percent, the setting holds 0..255
    const char *const *names;
    const int32_t *values;
    uint8_t count;
    const menu_item_t *sub;    // MENU_SUB: `count` items
    int32_t (*get)(void *ctx); // values that are no plain setting (e.g. the clock time)
    esp_err_t (*set)(void *ctx, int32_t value);
    void (*info)(void *ctx, char *out, size_t size);
};

typedef struct {
    void *ctx;
    /** Name of the i-th available face, NULL after the last one (MENU_FACE). */
    const char *(*face_at)(void *ctx, size_t index);
} menu_env_t;

typedef enum {
    MENU_ACT_NONE,
    MENU_ACT_NEXT,
    MENU_ACT_PREV,
    MENU_ACT_OK,
    MENU_ACT_BACK,
} menu_action_t;

typedef struct {
    const menu_item_t *items;
    size_t count; // without the virtual Back / Exit entry
    size_t index;
    const char *title; // label of the submenu, NULL at the top
} menu_level_t;

typedef struct {
    menu_env_t env;
    menu_level_t stack[MENU_DEPTH];
    int depth; // index of the current level
    bool editing;
    int field;          // MENU_TIME: 0 hours, 1 tens of minutes, 2 minutes
    int32_t edit_value; // MENU_TIME: value being edited
    int32_t orig;       // value before editing (restored by BACK / menu_cancel)
    char orig_face[32];
} menu_t;

typedef enum {
    MENU_STAY,
    MENU_LEAVE,
} menu_result_t;

void menu_init(menu_t *m, const menu_item_t *items, size_t count, const menu_env_t *env);

/** Button gesture -> action (see the table above). */
menu_action_t menu_action(const input_event_t *ev, menu_keys_t keys);

/** Handle an action. */
menu_result_t menu_event(menu_t *m, menu_action_t action);

/** Abandon an edit (restores the old value), e.g. on timeout. */
void menu_cancel(menu_t *m);

// --- view model ------------------------------------------------------------------------------

/** Entries of the current list including the final Back / Exit. */
size_t menu_entries(const menu_t *m);

size_t menu_selected(const menu_t *m);

/** Title of the current list: the submenu label, "Menu" at the top. */
const char *menu_title(const menu_t *m);

/** Label of entry i ("Back" / "Exit" for the last one). */
const char *menu_label(const menu_t *m, size_t i);

/** The item of entry i, NULL for Back / Exit. */
const menu_item_t *menu_item_at(const menu_t *m, size_t i);

/** Value text of entry i ("" for submenus and Back / Exit). */
void menu_value(const menu_t *m, size_t i, char out[MENU_VALUE]);

/**
 * Characters of the selected value that are being edited: whole value (start 0, len = strlen)
 * or one time field. Returns false if not editing.
 */
bool menu_edit_span(const menu_t *m, size_t *start, size_t *len);

/** Field of a time being edited: 0 hours, 1 tens of minutes, 2 minutes; -1 if none. */
int menu_time_field(const menu_t *m);

/** True while a clock face is being chosen (renderers show the face itself). */
bool menu_choosing_face(const menu_t *m);

/** False when OK has no effect on the selected entry (an information entry). */
bool menu_can_ok(const menu_t *m);

/**
 * What the buttons do now: short lines, e.g. "CLICK: NEXT" / "HOLD: OPEN"; line3 is only set
 * on three-button boards ("HOLD: BACK"), else empty.
 */
void menu_hint(const menu_t *m, menu_keys_t keys, char line1[MENU_HINT], char line2[MENU_HINT],
               char line3[MENU_HINT]);

#ifdef __cplusplus
}
#endif
