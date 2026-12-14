// SPDX-License-Identifier: GPL-3.0-or-later
// Settings menu logic, see menu.h.

#include "menu.h"

#include <stdio.h>
#include <string.h>

#include "config.h"

void menu_init(menu_t *m, const menu_item_t *items, size_t count, const menu_env_t *env)
{
    memset(m, 0, sizeof(*m));
    m->stack[0] = (menu_level_t){.items = items, .count = count};
    if (env) {
        m->env = *env;
    }
}

static const menu_level_t *level(const menu_t *m)
{
    return &m->stack[m->depth];
}

const menu_item_t *menu_item_at(const menu_t *m, size_t i)
{
    const menu_level_t *l = level(m);
    return i < l->count ? &l->items[i] : NULL;
}

static const menu_item_t *cur(const menu_t *m)
{
    return menu_item_at(m, level(m)->index);
}

// --- values ----------------------------------------------------------------------------------

static int32_t get_value(const menu_t *m, const menu_item_t *it)
{
    int32_t v = it->min;
    if (it->get) {
        v = it->get(m->env.ctx);
    } else if (it->kind == MENU_BOOL) {
        bool b = false;
        cfg_get_bool(it->key, &b);
        v = b;
    } else {
        cfg_get_int(it->key, &v);
    }
    if (it->percent) {
        v = (v * 100 + 127) / 255;
    }
    return v;
}

static void set_value(const menu_t *m, const menu_item_t *it, int32_t v)
{
    if (it->percent) {
        v = (v * 255 + 50) / 100;
    }
    if (it->set) {
        it->set(m->env.ctx, v);
    } else if (it->kind == MENU_BOOL) {
        cfg_set_bool(it->key, v != 0);
    } else {
        cfg_set_int(it->key, v);
    }
}

static int choice_index(const menu_item_t *it, int32_t v)
{
    for (int i = 0; i < it->count; i++) {
        if ((it->values ? it->values[i] : i) == v) {
            return i;
        }
    }
    return -1; // a value that is not in the list (set elsewhere)
}

static void face_setting(char *out, size_t size)
{
    out[0] = '\0';
    cfg_get_str("clock.face", out, size);
}

/** Index of the active face in the list, -1 if it is not there; *count = number of faces. */
static int face_index(const menu_t *m, size_t *count)
{
    char name[CFG_STR_MAX];
    face_setting(name, sizeof(name));
    int found = -1;
    size_t n = 0;
    for (const char *f; m->env.face_at && (f = m->env.face_at(m->env.ctx, n)) != NULL; n++) {
        if (found < 0 && strcmp(f, name) == 0) {
            found = (int)n;
        }
    }
    *count = n;
    return found;
}

/** Next / previous value on the grid min, min + step, ... max, wrapping at both ends. */
static int32_t step_int(const menu_item_t *it, int32_t v, int dir)
{
    int32_t step = it->step > 0 ? it->step : 1;
    if (dir > 0) {
        if (v >= it->max) {
            return it->min;
        }
        if (v < it->min) {
            return it->min;
        }
        int32_t n = it->min + ((v - it->min) / step + 1) * step;
        return n > it->max ? it->max : n;
    }
    if (v <= it->min) {
        return it->max;
    }
    if (v > it->max) {
        return it->max;
    }
    int32_t k = (v - it->min + step - 1) / step - 1; // grid point below v
    return it->min + k * step;
}

static int32_t step_time(int32_t v, int field, int dir)
{
    int32_t h = v / 60 % 24, tens = v % 60 / 10, ones = v % 10;
    if (field == 0) {
        h = (h + dir + 24) % 24;
    } else if (field == 1) {
        tens = (tens + dir + 6) % 6;
    } else {
        ones = (ones + dir + 10) % 10;
    }
    return h * 60 + tens * 10 + ones;
}

static void change(menu_t *m, int dir)
{
    const menu_item_t *it = cur(m);
    switch (it->kind) {
        case MENU_INT:
            set_value(m, it, step_int(it, get_value(m, it), dir));
            break;
        case MENU_TIME:
            m->edit_value = step_time(m->edit_value, m->field, dir);
            break;
        case MENU_CHOICE: {
            int i = choice_index(it, get_value(m, it));
            i = i < 0 ? 0 : (i + dir + it->count) % it->count;
            set_value(m, it, it->values ? it->values[i] : i);
            break;
        }
        case MENU_FACE: {
            size_t n;
            int i = face_index(m, &n);
            if (n) {
                i = i < 0 ? 0 : (int)((i + dir + (int)n) % (int)n);
                cfg_set_str("clock.face", m->env.face_at(m->env.ctx, (size_t)i));
            }
            break;
        }
        default:
            break;
    }
}

static void restore(menu_t *m)
{
    const menu_item_t *it = cur(m);
    if (it->kind == MENU_FACE) {
        cfg_set_str("clock.face", m->orig_face);
    } else if (it->kind == MENU_INT || it->kind == MENU_CHOICE) {
        set_value(m, it, m->orig);
    } // a time is only set on the last OK
}

// --- actions ---------------------------------------------------------------------------------

menu_action_t menu_action(const input_event_t *ev, menu_keys_t keys)
{
    bool click = ev->type == INPUT_EV_CLICK;
    bool hold = ev->type == INPUT_EV_HOLD;
    if (keys == MENU_KEYS_ONE) {
        if (ev->button != INPUT_BTN_MODE) {
            return MENU_ACT_NONE;
        }
        return click ? MENU_ACT_NEXT : hold ? MENU_ACT_OK : MENU_ACT_NONE;
    }
    bool repeat = click || hold || ev->type == INPUT_EV_HOLD_REPEAT;
    switch (ev->button) {
        case INPUT_BTN_LEFT:
            return repeat ? MENU_ACT_PREV : MENU_ACT_NONE;
        case INPUT_BTN_RIGHT:
            return repeat ? MENU_ACT_NEXT : MENU_ACT_NONE;
        case INPUT_BTN_MODE:
            if (keys == MENU_KEYS_THREE) { // no power button: holding MODE goes back
                return click ? MENU_ACT_OK : hold ? MENU_ACT_BACK : MENU_ACT_NONE;
            }
            return click || hold ? MENU_ACT_OK : MENU_ACT_NONE;
        case INPUT_BTN_POWER:
            return click ? MENU_ACT_BACK : MENU_ACT_NONE;
        default:
            return MENU_ACT_NONE;
    }
}

static menu_result_t go_up(menu_t *m)
{
    if (m->depth == 0) {
        return MENU_LEAVE;
    }
    m->depth--;
    return MENU_STAY;
}

static menu_result_t ok(menu_t *m)
{
    const menu_item_t *it = cur(m);
    if (!it) {
        return go_up(m); // Back / Exit
    }
    switch (it->kind) {
        case MENU_SUB:
            if (m->depth + 1 < MENU_DEPTH && it->sub && it->count) {
                m->stack[++m->depth] =
                    (menu_level_t){.items = it->sub, .count = it->count, .title = it->label};
            }
            break;
        case MENU_BOOL:
            set_value(m, it, !get_value(m, it));
            break;
        case MENU_INFO:
            break;
        case MENU_TIME:
            m->edit_value = get_value(m, it);
            m->field = 0;
            m->editing = true;
            break;
        case MENU_FACE:
            face_setting(m->orig_face, sizeof(m->orig_face));
            m->editing = true;
            break;
        case MENU_INT:
        case MENU_CHOICE:
            m->orig = get_value(m, it);
            m->editing = true;
            break;
    }
    return MENU_STAY;
}

static void edit(menu_t *m, menu_action_t a)
{
    const menu_item_t *it = cur(m);
    if (a == MENU_ACT_NEXT || a == MENU_ACT_PREV) {
        change(m, a == MENU_ACT_NEXT ? +1 : -1);
    } else if (a == MENU_ACT_OK) {
        if (it->kind == MENU_TIME && m->field < 2) {
            m->field++;
            return;
        }
        if (it->kind == MENU_TIME) {
            set_value(m, it, m->edit_value);
        }
        m->editing = false;
    } else if (a == MENU_ACT_BACK) {
        if (it->kind == MENU_TIME && m->field > 0) {
            m->field--;
            return;
        }
        restore(m);
        m->editing = false;
    }
}

menu_result_t menu_event(menu_t *m, menu_action_t a)
{
    if (m->editing) {
        edit(m, a);
        return MENU_STAY;
    }
    menu_level_t *l = &m->stack[m->depth];
    size_t n = l->count + 1;
    switch (a) {
        case MENU_ACT_NEXT:
            l->index = (l->index + 1) % n;
            break;
        case MENU_ACT_PREV:
            l->index = (l->index + n - 1) % n;
            break;
        case MENU_ACT_OK:
            return ok(m);
        case MENU_ACT_BACK:
            return go_up(m);
        default:
            break;
    }
    return MENU_STAY;
}

void menu_cancel(menu_t *m)
{
    if (m->editing) {
        restore(m);
        m->editing = false;
    }
}

// --- view model ------------------------------------------------------------------------------

size_t menu_entries(const menu_t *m)
{
    return level(m)->count + 1;
}

size_t menu_selected(const menu_t *m)
{
    return level(m)->index;
}

const char *menu_title(const menu_t *m)
{
    return m->depth ? level(m)->title : "Menu";
}

const char *menu_label(const menu_t *m, size_t i)
{
    const menu_item_t *it = menu_item_at(m, i);
    if (it) {
        return it->label;
    }
    return m->depth ? "Back" : "Exit";
}

void menu_value(const menu_t *m, size_t i, char out[MENU_VALUE])
{
    out[0] = '\0';
    const menu_item_t *it = menu_item_at(m, i);
    if (!it) {
        return;
    }
    bool edited = m->editing && i == menu_selected(m);
    int32_t v;
    switch (it->kind) {
        case MENU_SUB:
            break;
        case MENU_BOOL:
            snprintf(out, MENU_VALUE, "%s", get_value(m, it) ? "On" : "Off");
            break;
        case MENU_INT:
            snprintf(out, MENU_VALUE, it->percent ? "%ld%%" : "%ld", (long)get_value(m, it));
            break;
        case MENU_TIME:
            v = edited ? m->edit_value : get_value(m, it);
            snprintf(out, MENU_VALUE, "%02ld:%02ld", (long)(v / 60 % 24), (long)(v % 60));
            break;
        case MENU_CHOICE: {
            int c = choice_index(it, get_value(m, it));
            snprintf(out, MENU_VALUE, "%s", c < 0 ? "Custom" : it->names[c]);
            break;
        }
        case MENU_FACE:
            face_setting(out, MENU_VALUE);
            break;
        case MENU_INFO:
            if (it->info) {
                it->info(m->env.ctx, out, MENU_VALUE);
            }
            break;
    }
}

bool menu_edit_span(const menu_t *m, size_t *start, size_t *len)
{
    if (!m->editing) {
        return false;
    }
    if (cur(m)->kind == MENU_TIME) {
        static const uint8_t START[] = {0, 3, 4}, LEN[] = {2, 1, 1};
        *start = START[m->field];
        *len = LEN[m->field];
        return true;
    }
    char v[MENU_VALUE];
    menu_value(m, menu_selected(m), v);
    *start = 0;
    *len = strlen(v);
    return true;
}

int menu_time_field(const menu_t *m)
{
    return m->editing && cur(m)->kind == MENU_TIME ? m->field : -1;
}

bool menu_choosing_face(const menu_t *m)
{
    return m->editing && cur(m)->kind == MENU_FACE;
}

bool menu_can_ok(const menu_t *m)
{
    const menu_item_t *it = cur(m);
    return m->editing || !it || it->kind != MENU_INFO;
}

void menu_hint(const menu_t *m, menu_keys_t keys, char line1[MENU_HINT], char line2[MENU_HINT],
               char line3[MENU_HINT])
{
    bool one_button = keys == MENU_KEYS_ONE;
    const menu_item_t *it = cur(m);
    const char *verb;
    if (m->editing) {
        verb = it->kind == MENU_TIME && m->field < 2 ? "NEXT" : "SAVE";
    } else if (!it) {
        verb = m->depth ? "BACK" : "EXIT";
    } else if (it->kind == MENU_SUB) {
        verb = "OPEN";
    } else if (it->kind == MENU_BOOL) {
        verb = get_value(m, it) ? "OFF" : "ON";
    } else if (!menu_can_ok(m)) {
        verb = NULL;
    } else {
        verb = "EDIT";
    }
    if (one_button) {
        snprintf(line1, MENU_HINT, "CLICK: NEXT");
    } else {
        snprintf(line1, MENU_HINT, "%s", m->editing ? "< > CHANGE" : "< > MOVE");
    }
    line2[0] = '\0';
    if (verb) {
        snprintf(line2, MENU_HINT, "%s: %s", one_button ? "HOLD" : "MODE", verb);
    }
    line3[0] = '\0';
    if (keys == MENU_KEYS_THREE) {
        const char *back = !m->editing                             ? (m->depth ? "BACK" : "EXIT")
                           : it->kind == MENU_TIME && m->field > 0 ? "BACK"
                                                                   : "UNDO";
        snprintf(line3, MENU_HINT, "HOLD: %s", back);
    }
}
