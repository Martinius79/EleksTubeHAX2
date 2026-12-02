// SPDX-License-Identifier: GPL-3.0-or-later
// Settings menu logic, see menu.h.

#include "menu.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "config.h"

#define FAST_AFTER 4 // hold repeats with the normal step before the fast step is used

void menu_init(menu_t *m, const menu_item_t *items, size_t count, const menu_env_t *env)
{
    memset(m, 0, sizeof(*m));
    m->items = items;
    m->count = count;
    if (env) {
        m->env = *env;
    }
}

static const menu_item_t *cur(const menu_t *m)
{
    return &m->items[m->index];
}

static int32_t get_value(const menu_t *m, const menu_item_t *it)
{
    if (it->get) {
        return it->get(m->env.ctx);
    }
    int32_t v = it->min;
    cfg_get_int(it->key, &v);
    return v;
}

static void set_value(const menu_t *m, const menu_item_t *it, int32_t v)
{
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

/** Index of the active face in the list, -1 if it is not there. */
static int face_index(const menu_t *m, size_t *count)
{
    char name[CFG_STR_MAX] = "";
    cfg_get_str("clock.face", name, sizeof(name));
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

static void change(menu_t *m, int dir, bool fast)
{
    const menu_item_t *it = cur(m);
    switch (it->kind) {
        case MENU_BOOL:
            set_value(m, it, !get_value(m, it));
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
        case MENU_INT:
        case MENU_TIME: {
            int32_t step = fast && it->fast ? it->fast : (it->step ? it->step : 1);
            int32_t v = get_value(m, it) + dir * step;
            if (v > it->max) {
                v = it->wrap ? it->min + (v - it->max - 1) : it->max;
            } else if (v < it->min) {
                v = it->wrap ? it->max - (it->min - v - 1) : it->min;
            }
            set_value(m, it, v);
            break;
        }
        case MENU_EXIT:
            break;
    }
}

menu_result_t menu_event(menu_t *m, const input_event_t *ev)
{
    if (!m->count) {
        return MENU_LEAVE;
    }
    if (ev->type != INPUT_EV_HOLD_REPEAT) {
        m->repeats = 0;
    }
    if (!m->editing) {
        if (ev->type == INPUT_EV_CLICK && ev->clicks == 1) {
            m->index = (m->index + 1) % m->count;
        } else if (ev->type == INPUT_EV_CLICK && ev->clicks == 2) {
            m->index = (m->index + m->count - 1) % m->count;
        } else if (ev->type == INPUT_EV_CLICK && ev->clicks >= 3) {
            return MENU_LEAVE;
        } else if (ev->type == INPUT_EV_HOLD && ev->clicks == 1) {
            if (cur(m)->kind == MENU_EXIT) {
                return MENU_LEAVE;
            }
            m->editing = true;
        }
        return MENU_STAY;
    }
    if (ev->type == INPUT_EV_CLICK && ev->clicks == 1) {
        change(m, +1, false);
    } else if (ev->type == INPUT_EV_CLICK && ev->clicks == 2) {
        change(m, -1, false);
    } else if (ev->type == INPUT_EV_CLICK && ev->clicks >= 3) {
        m->editing = false;
    } else if (ev->type == INPUT_EV_HOLD_REPEAT && ev->clicks <= 2) {
        m->repeats++;
        change(m, ev->clicks == 1 ? +1 : -1, m->repeats > FAST_AFTER);
    }
    return MENU_STAY;
}

/** Copy upper case, at most MENU_TEXT characters, centred. */
static void put(char out[MENU_TEXT + 1], const char *s)
{
    size_t n = strlen(s);
    n = n > MENU_TEXT ? MENU_TEXT : n;
    size_t pad = (MENU_TEXT - n) / 2;
    memset(out, ' ', MENU_TEXT);
    for (size_t i = 0; i < n; i++) {
        out[pad + i] = (char)toupper((unsigned char)s[i]);
    }
    out[MENU_TEXT] = '\0';
}

void menu_text(const menu_t *m, char label[MENU_TEXT + 1], char value[MENU_TEXT + 1])
{
    if (!m->count) {
        put(label, "");
        put(value, "");
        return;
    }
    const menu_item_t *it = cur(m);
    put(label, it->label);
    char buf[CFG_STR_MAX] = "";
    int32_t v;
    switch (it->kind) {
        case MENU_BOOL:
            snprintf(buf, sizeof(buf), "%s", get_value(m, it) ? "ON" : "OFF");
            break;
        case MENU_INT:
            snprintf(buf, sizeof(buf), "%ld", (long)get_value(m, it));
            break;
        case MENU_TIME:
            v = get_value(m, it);
            snprintf(buf, sizeof(buf), "%02ld:%02ld", (long)(v / 60 % 24), (long)(v % 60));
            break;
        case MENU_CHOICE: {
            int i = choice_index(it, get_value(m, it));
            snprintf(buf, sizeof(buf), "%s", i < 0 ? "-" : it->names[i]);
            break;
        }
        case MENU_FACE:
            cfg_get_str("clock.face", buf, sizeof(buf));
            break;
        case MENU_EXIT:
            break;
    }
    put(value, buf);
}
