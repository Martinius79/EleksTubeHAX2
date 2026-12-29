// SPDX-License-Identifier: GPL-3.0-or-later
// Clock logic without hardware: time -> digits, night mode with manual overrides.

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "board.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CLOCK_BLANK    0xFF // digit value for an empty (blank) display
#define CLOCK_COLON    0xFE // digit value for a colon
#define CLOCK_AM       0xFD // digit values for the AM / PM indicator
#define CLOCK_PM       0xFC
#define CLOCK_WITH_DOT 0x40 // added to a digit 0..9: with a dot at its lower right

/**
 * Digits for a local time. Index convention as board.h: [0] = seconds ones ... [5] = hours
 * tens. h24 = false gives 12-hour time (0 and 12 -> 12). Without `leading_zero` the hours
 * tens digit is CLOCK_BLANK when it would be 0.
 */
void clock_digits(const struct tm *t, bool h24, bool leading_zero,
                  uint8_t digits[BOARD_NUM_DIGITS]);

/** What the tubes show (setting clock.digits). */
typedef enum {
    CLOCK_LAYOUT_SECONDS = 0, // hours, minutes, seconds
    CLOCK_LAYOUT_LEFT = 1,    // "HH:MM_", the colon takes a tube
    CLOCK_LAYOUT_RIGHT = 2,   // "_HH:MM"
} clock_layout_t;

typedef struct {
    clock_layout_t layout;
    bool h24, leading_zero; // as clock_digits()
    bool blink;             // four digits: the colon is off in odd seconds
    bool ampm;              // four digits, 12-hour time: AM / PM on the spare tube
} clock_style_t;

/**
 * What the six tubes show at the local time `t`: clock_digits(), or four digits with a colon.
 * Index convention as clock_digits().
 */
void clock_time_digits(const struct tm *t, const clock_style_t *style,
                       uint8_t digits[BOARD_NUM_DIGITS]);

/** When the date is shown (setting date.mode). */
typedef enum {
    CLOCK_DATE_OFF = 0,
    CLOCK_DATE_ALTERNATING = 1, // for `secs` seconds in the middle of every `every` seconds
    CLOCK_DATE_ONLY = 2,
} clock_date_mode_t;

/** Order of the date on the tubes, from the left (setting date.format). */
typedef enum {
    CLOCK_DATE_DMY = 0,
    CLOCK_DATE_MDY = 1,
    CLOCK_DATE_YMD = 2,
} clock_date_format_t;

/**
 * Digits for the date, two each for day, month and year; with `dots` as "29.12.26" (a dot in the
 * tube of the second and the fourth digit, CLOCK_WITH_DOT). Index convention as clock_digits().
 */
void clock_date_digits(const struct tm *t, clock_date_format_t format, bool dots,
                       uint8_t digits[BOARD_NUM_DIGITS]);

/**
 * Is the date shown at the local time `t`? The periods count from midnight, so with every = 60 the
 * date comes at half a minute and the change of the minute stays visible. The date never takes
 * more than half of a period.
 */
bool clock_date_shown(const struct tm *t, clock_date_mode_t mode, int every, int secs);

/**
 * Bit mask of digits whose value changed (bit n = digit n); all digits if `force`.
 * Lets the renderer redraw only what changed - usually one digit per second.
 */
uint8_t clock_changed(const uint8_t prev[BOARD_NUM_DIGITS], const uint8_t now[BOARD_NUM_DIGITS],
                      bool force);

/** True for afternoon/evening hours (12:00-23:59) - for an AM/PM indicator. */
bool clock_is_pm(const struct tm *t);

/** Minutes since local midnight (0..1439). */
int clock_minute_of_day(const struct tm *t);

/**
 * Is `minute` inside the night window [start, end)? Windows may wrap over midnight
 * (start > end, e.g. 22:00-07:00). start == end means no night at all.
 */
bool clock_in_window(int minute, int start, int end);

/** Brightness levels (0..255) for displays and backlight. */
typedef struct {
    uint8_t display;
    uint8_t backlight;
} clock_levels_t;

/**
 * Night mode state. Manual brightness changes apply to the current period (day or night) only
 * and are kept until the period changes - no hourly reset (v1 TODO).
 */
typedef struct {
    bool initialised;
    bool night;          // current period
    bool override_disp;  // manual display level set in this period
    bool override_light; // manual backlight level set in this period
    clock_levels_t manual;
} clock_night_t;

typedef struct {
    bool enabled;
    int start, end;       // minutes after midnight
    clock_levels_t day;   // configured day levels
    clock_levels_t night; // configured night levels
} clock_night_cfg_t;

/**
 * Update for the current minute. Returns true if the period changed (manual overrides are
 * dropped then). `out` receives the levels to apply now.
 */
bool clock_night_update(clock_night_t *st, const clock_night_cfg_t *cfg, int minute,
                        clock_levels_t *out);

/** The user changed a level by hand; it stays until the period changes. */
void clock_night_set_display(clock_night_t *st, uint8_t level);
void clock_night_set_backlight(clock_night_t *st, uint8_t level);

/** What the power button switches (settings disp.on, led.mode, led2.mode, led.last, led2.last). */
typedef struct {
    bool display;
    int led, led2;           // effects of tubes and stripe; led2 < 0: as the tubes
    int led_last, led2_last; // effects the button switched off, 0: none
} clock_power_t;

/**
 * One press of the power button: LEDs off -> displays off as well -> everything on again. Without
 * visible LEDs (`leds_visible` false: brightness 0) the first step is left out. Only effects the
 * button itself switched off come back: LEDs the user disabled stay off.
 */
void clock_power_next(clock_power_t *p, bool leds_visible);

#ifdef __cplusplus
}
#endif
