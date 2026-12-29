// SPDX-License-Identifier: GPL-3.0-or-later
// Clock logic without hardware (see clock.h).

#include "clock.h"

void clock_digits(const struct tm *t, bool h24, bool leading_zero, uint8_t digits[BOARD_NUM_DIGITS])
{
    int hour = t->tm_hour;
    if (!h24) {
        hour %= 12;
        if (hour == 0) {
            hour = 12;
        }
    }
    digits[0] = (uint8_t)(t->tm_sec % 10);
    digits[1] = (uint8_t)(t->tm_sec / 10);
    digits[2] = (uint8_t)(t->tm_min % 10);
    digits[3] = (uint8_t)(t->tm_min / 10);
    digits[4] = (uint8_t)(hour % 10);
    digits[5] = (uint8_t)(hour / 10);
    if (!leading_zero && digits[5] == 0) {
        digits[5] = CLOCK_BLANK;
    }
}

void clock_time_digits(const struct tm *t, const clock_style_t *style,
                       uint8_t digits[BOARD_NUM_DIGITS])
{
    clock_digits(t, style->h24, style->leading_zero, digits);
    if (style->layout != CLOCK_LAYOUT_LEFT && style->layout != CLOCK_LAYOUT_RIGHT) {
        return;
    }
    const uint8_t hhmm[4] = {digits[5], digits[4], digits[3], digits[2]}; // from the left
    int left = style->layout == CLOCK_LAYOUT_LEFT ? 5 : 4;
    int spare = style->layout == CLOCK_LAYOUT_LEFT ? 0 : 5;
    digits[left] = hhmm[0];
    digits[left - 1] = hhmm[1];
    digits[left - 2] = style->blink && t->tm_sec % 2 != 0 ? CLOCK_BLANK : CLOCK_COLON;
    digits[left - 3] = hhmm[2];
    digits[left - 4] = hhmm[3];
    digits[spare] = style->h24 || !style->ampm ? CLOCK_BLANK : clock_is_pm(t) ? CLOCK_PM : CLOCK_AM;
}

void clock_date_digits(const struct tm *t, clock_date_format_t format, bool year,
                       uint8_t digits[BOARD_NUM_DIGITS])
{
    int day = t->tm_mday, month = t->tm_mon + 1;
    int left = day, middle = month, right = t->tm_year % 100;
    if (!year) {
        int first = format == CLOCK_DATE_DMY ? day : month, second = day + month - first;
        digits[5] = (uint8_t)(first / 10);
        digits[4] = (uint8_t)(first % 10);
        digits[3] = CLOCK_DOT;
        digits[2] = (uint8_t)(second / 10);
        digits[1] = (uint8_t)(second % 10);
        digits[0] = format == CLOCK_DATE_DMY ? CLOCK_DOT : CLOCK_BLANK;
        return;
    }
    if (format == CLOCK_DATE_MDY) {
        left = month;
        middle = day;
    } else if (format == CLOCK_DATE_YMD) {
        left = right;
        right = day;
    }
    digits[0] = (uint8_t)(right % 10);
    digits[1] = (uint8_t)(right / 10);
    digits[2] = (uint8_t)(middle % 10);
    digits[3] = (uint8_t)(middle / 10);
    digits[4] = (uint8_t)(left % 10);
    digits[5] = (uint8_t)(left / 10);
}

bool clock_date_shown(const struct tm *t, clock_date_mode_t mode, int every, int secs)
{
    if (mode != CLOCK_DATE_ALTERNATING || every < 2) {
        return mode == CLOCK_DATE_ONLY;
    }
    int at = (t->tm_hour * 3600 + t->tm_min * 60 + t->tm_sec) % every - every / 2;
    return at >= 0 && at < secs; // the period ends after its second half, so this is the limit
}

uint8_t clock_changed(const uint8_t prev[BOARD_NUM_DIGITS], const uint8_t now[BOARD_NUM_DIGITS],
                      bool force)
{
    uint8_t mask = 0;
    for (int i = 0; i < BOARD_NUM_DIGITS; i++) {
        if (force || prev[i] != now[i]) {
            mask |= (uint8_t)(1u << i);
        }
    }
    return mask;
}

bool clock_is_pm(const struct tm *t)
{
    return t->tm_hour >= 12;
}

int clock_minute_of_day(const struct tm *t)
{
    return t->tm_hour * 60 + t->tm_min;
}

bool clock_in_window(int minute, int start, int end)
{
    if (start == end) {
        return false;
    }
    if (start < end) {
        return minute >= start && minute < end;
    }
    return minute >= start || minute < end; // wraps over midnight
}

bool clock_night_update(clock_night_t *st, const clock_night_cfg_t *cfg, int minute,
                        clock_levels_t *out)
{
    bool night = cfg->enabled && clock_in_window(minute, cfg->start, cfg->end);
    bool changed = !st->initialised || night != st->night;
    if (changed) {
        st->initialised = true;
        st->night = night;
        st->override_disp = false;
        st->override_light = false;
    }
    clock_levels_t base = night ? cfg->night : cfg->day;
    out->display = st->override_disp ? st->manual.display : base.display;
    out->backlight = st->override_light ? st->manual.backlight : base.backlight;
    return changed;
}

void clock_night_set_display(clock_night_t *st, uint8_t level)
{
    st->override_disp = true;
    st->manual.display = level;
}

void clock_night_set_backlight(clock_night_t *st, uint8_t level)
{
    st->override_light = true;
    st->manual.backlight = level;
}

void clock_power_next(clock_power_t *p, bool leds_visible)
{
    bool lit = p->led > 0 || p->led2 > 0;
    if (!p->display) {
        p->display = true;
        if (!lit) { // else they were switched on meanwhile, e.g. by Home Assistant
            p->led = p->led_last > 0 ? p->led_last : p->led;
            p->led2 = p->led2_last > 0 ? p->led2_last : p->led2;
        }
        p->led_last = p->led2_last = 0;
        return;
    }
    if (!lit || !leds_visible) {
        p->display = false;
    }
    if (lit) {
        p->led_last = p->led;
        p->led2_last = p->led2 > 0 ? p->led2 : 0;
        p->led = 0;
        p->led2 = p->led2 > 0 ? 0 : p->led2;
    }
}
