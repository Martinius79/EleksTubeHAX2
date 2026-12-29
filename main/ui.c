// SPDX-License-Identifier: GPL-3.0-or-later
// User interface: one task owns the displays and switches between
//   CLOCK - time -> digits -> face glyphs
//   NAME  - after a face change in the clock: hours and minutes in the new face plus its name
//   MENU  - settings menu (components/menu), drawn as tiles or as a text strip (`menu.style`)
//   RESET - the mode button was held at power-on: countdown to a factory reset (P5.6),
//           releasing it cancels
// Night levels for displays and backlight are applied in every mode.
//
// Buttons in the clock:
//   one button:    click = next face, double click = power, hold = menu
//   four buttons:  LEFT / RIGHT = previous / next face, MODE = menu, POWER = power
//   three buttons: as four, hold LEFT = power
// "Power" steps through: LEDs off - displays off as well - everything on. While the displays are
// off, every button switches everything on.
// Menu buttons: see menu.h.

#include "ui.h"

#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "backlight.h"
#include "bl_colors.h"
#include "board.h"
#include "clock.h"
#include "config.h"
#include "display.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "etf.h"
#include "faceview.h"
#include "factory.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "hwclock.h"
#include "menu.h"
#include "mqtt_ha.h"
#include "net.h"
#include "text.h"
#include "timekeeping.h"

static const char *TAG = "ui";

#define TICK_MS         50 // at most; shorter before the next second (ticks_to_wait)
#define MARQUEE_STEP_MS 300
#define HOLD_SHOW_MS    150 // a press shows the hold progress after this time
#define MAX_FACES       48
#define SETUP_PERIOD_S  30 // while the setup network is open: the hint every 30 s ...
#define SETUP_SHOW_S    10 // ... for 10 s, the clock in between

#define STYLE_STRIP 0
#define STYLE_TILES 1

typedef enum {
    MODE_CLOCK,
    MODE_NAME,
    MODE_RESET,
    MODE_MENU,
} ui_mode_t;

typedef enum {
    VIEW_NONE,
    VIEW_CLOCK,
    VIEW_PREVIEW,
    VIEW_MENU,
    VIEW_TIME,
    VIEW_SETUP,
    VIEW_RESET,
} ui_view_t;

static struct {
    QueueHandle_t events;
    bool one_button;
    menu_keys_t keys;
    uint16_t long_ms;
    ui_mode_t mode;
    ui_view_t view;
    int style;
    clock_night_t night;
    char face[CFG_STR_MAX];
    menu_t menu;
    int64_t last_input_us;
    bool on;                                // displays on (disp.on)
    bool was_on;                            // as last passed to display_power()
    uint8_t led_level;                      // backlight level of the current period
    int flash_tube;                         // digit flash preview in the menu
    uint8_t shown_digits[BOARD_NUM_DIGITS]; // digits of the clock view (digit flash effect)
    char faces[MAX_FACES][CFG_STR_MAX];
    size_t face_count;
    struct {
        uint16_t text, dim, dark, edit; // RGB565, from the menu.* settings
    } col;
    // what the preview shows on its four face panels
    bool preview_valid;
    uint8_t preview_digits[4];
    int reset_left; // RESET: seconds shown in the countdown
} s;

static bool cfg_bool(const char *key, bool def)
{
    bool v = def;
    cfg_get_bool(key, &v);
    return v;
}

static int cfg_int(const char *key, int def)
{
    int32_t v = def;
    cfg_get_int(key, &v);
    return (int)v;
}

/** True if the secret string setting `key` is set (its value is not needed). */
static bool cfg_set_secret(const char *key)
{
    char v[CFG_STR_MAX] = "";
    cfg_get_str(key, v, sizeof(v));
    bool set = v[0] != '\0';
    memset(v, 0, sizeof(v));
    return set;
}

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void local_now(struct tm *t)
{
    time_t now = time(NULL);
    localtime_r(&now, t);
}

static uint16_t rgb565(int32_t rgb)
{
    return (uint16_t)(((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F));
}

/** Menu colours from the settings (they may be changed at any time). */
static void load_colors(void)
{
    int32_t text = cfg_int("menu.color", 0xFFA030), dim = cfg_int("menu.dim", 0xD08830);
    s.col.text = rgb565(text);
    s.col.dim = rgb565(dim);
    s.col.dark = rgb565((dim >> 1) & 0x7F7F7F); // half of the secondary colour
    s.col.edit = rgb565(cfg_int("menu.edit", 0xFFFFFF));
}

/** Blink phase of the field being changed: on for 70 % of the period, right after an input. */
static bool blink_on(void)
{
    int period = cfg_int("menu.blink", 500);
    if (period <= 0) {
        return true;
    }
    int64_t since = (esp_timer_get_time() - s.last_input_us) / 1000;
    return since % period < period * 7 / 10;
}

static void invalidate_all(void)
{
    faceview_invalidate();
    text_invalidate();
    s.preview_valid = false;
}

// --- levels and faces ------------------------------------------------------------------------

static void update_levels(const struct tm *t)
{
    clock_night_cfg_t nc = {
        .enabled = cfg_bool("night.on", false),
        .start = cfg_int("night.start", 22 * 60),
        .end = cfg_int("night.end", 7 * 60),
        .day = {.display = (uint8_t)cfg_int("disp.bright", 255),
                .backlight = (uint8_t)cfg_int("led.bright", 128)},
        .night = {.display = (uint8_t)cfg_int("night.bright", 51),
                  .backlight = (uint8_t)cfg_int("night.led", 26)},
    };
    clock_levels_t lv;
    if (clock_night_update(&s.night, &nc, clock_minute_of_day(t), &lv)) {
        ESP_LOGI(TAG, "%s: display %u, backlight %u", s.night.night ? "night" : "day", lv.display,
                 lv.backlight);
        mqtt_ha_publish_soon(); // Home Assistant shows the levels of the new period
    }
    s.led_level = lv.backlight;
    s.on = cfg_bool("disp.on", true) || s.mode == MODE_RESET;
    // everything off: no hour chime either
    bool dark = !s.on && cfg_int("led.mode", 1) == 0 && cfg_int("led2.mode", -1) <= 0;
    int night_effect = s.night.night ? cfg_int("night.mode", -1) : -1;
    if (dark || night_effect == 0) {
        s.led_level = 0;
    }
    backlight_set_effect(night_effect);
    backlight_set_level(s.led_level);
    bool redraw;
    const board_profile_t *board = board_get_active();
    bool hw = true;
    if (board && board->dim.optional) {
        hw = cfg_bool("disp.hwdim", true);
    }
    esp_err_t err = display_set_brightness(lv.display, hw, &redraw);
    if (err == ESP_OK && s.on != s.was_on) {
        err = display_power(s.on);
        redraw = true;
        s.was_on = s.on;
        ESP_LOGI(TAG, "displays %s", s.on ? "on" : "off");
        mqtt_ha_publish_soon();
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "brightness: %s", esp_err_to_name(err));
    } else if (redraw) {
        invalidate_all();
    }
}

static void update_levels_now(void)
{
    struct tm t;
    local_now(&t);
    update_levels(&t);
}

bool ui_is_night(void)
{
    return s.night.night;
}

/** Load the face of the settings if it changed. */
static void update_face(void)
{
    char want[CFG_STR_MAX];
    if (cfg_get_str("clock.face", want, sizeof(want)) == ESP_OK && strcmp(want, s.face) != 0) {
        strlcpy(s.face, want, sizeof(s.face));
        faceview_load(want); // on error the fallback stays until the setting changes
        s.preview_valid = false;
    }
}

static void collect_face(const char *name, void *ctx)
{
    if (s.face_count < MAX_FACES) {
        strlcpy(s.faces[s.face_count++], name, CFG_STR_MAX);
    }
}

static void refresh_faces(void)
{
    s.face_count = 0;
    faceview_list(collect_face, NULL);
}

static const char *face_at(void *ctx, size_t index)
{
    return index < s.face_count ? s.faces[index] : NULL;
}

/** Position (1-based) of the face setting in the list, 0 if it is not there. */
static size_t face_position(void)
{
    char name[CFG_STR_MAX] = "";
    cfg_get_str("clock.face", name, sizeof(name));
    for (size_t i = 0; i < s.face_count; i++) {
        if (strcmp(s.faces[i], name) == 0) {
            return i + 1;
        }
    }
    return 0;
}

// --- menu items ------------------------------------------------------------------------------

/** Brightness settings of the current period (day or night), so the change is visible. */
static const char *period_key(bool display)
{
    if (s.night.night) {
        return display ? "night.bright" : "night.led";
    }
    return display ? "disp.bright" : "led.bright";
}

static int32_t get_bright(void *ctx)
{
    return cfg_int(period_key(true), 255);
}

static esp_err_t set_bright(void *ctx, int32_t v)
{
    return cfg_set_int(period_key(true), v);
}

static int32_t get_led(void *ctx)
{
    return cfg_int(period_key(false), 128);
}

static esp_err_t set_led(void *ctx, int32_t v)
{
    return cfg_set_int(period_key(false), v);
}

/** Effect setting of the current period: at night night.mode, unless it says "as by day". */
static const char *effect_key(void)
{
    return s.night.night && cfg_int("night.mode", -1) >= 0 ? "night.mode" : "led.mode";
}

static int32_t get_effect(void *ctx)
{
    return cfg_int(effect_key(), 1);
}

static esp_err_t set_effect(void *ctx, int32_t v)
{
    if (v > 0 && cfg_int("led.mode", 1) == 0) {
        cfg_set_int("led.mode", v); // the night effect only shows on LEDs that are on
    }
    return cfg_set_int(effect_key(), v);
}

static int32_t get_clock(void *ctx)
{
    struct tm t;
    local_now(&t);
    return t.tm_hour * 60 + t.tm_min;
}

static esp_err_t set_clock(void *ctx, int32_t v)
{
    struct tm t;
    local_now(&t);
    t.tm_hour = v / 60;
    t.tm_min = v % 60;
    t.tm_sec = 0;
    t.tm_isdst = -1;
    time_t utc = mktime(&t);
    struct timeval tv = {.tv_sec = utc};
    settimeofday(&tv, NULL);
    tk_set_source(TK_SOURCE_MANUAL, utc);
    esp_err_t err = hwclock_set(utc);
    return err == ESP_ERR_NOT_SUPPORTED ? ESP_OK : err;
}

static void info_version(void *ctx, char *out, size_t size)
{
    snprintf(out, size, "%s", esp_app_get_description()->version);
}

static void info_faces(void *ctx, char *out, size_t size)
{
    snprintf(out, size, "%u", (unsigned)s.face_count);
}

static void info_memory(void *ctx, char *out, size_t size)
{
    snprintf(out, size, "%u KB",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024));
}

static void info_wifi(void *ctx, char *out, size_t size)
{
    net_status_t st;
    net_get_status(&st);
    if (st.state == NET_CONNECTED) {
        snprintf(out, size, "%s", st.ip);
    } else {
        snprintf(out, size, "%s", net_state_name(st.state));
    }
}

// led.mode 0..13 (backlight.h); the stripe (led2.mode) also knows -1, the first name
// and so does the night (night.mode)
#define EFFECT_NAMES                                                                               \
    "Off", "Constant", "Rainbow", "Pulse", "Breath", "Gradient", "Nixie glow", "Colour wave",      \
        "Seconds", "Digit flash", "Candle", "Sparkle", "Scanner", "Duo scanner"
static const char *const STRIPE_MODES[] = {"As the tubes", EFFECT_NAMES};
static const char *const NIGHT_MODES[] = {"As by day", EFFECT_NAMES};
static const int32_t STRIPE_MODE_VALUES[] = {-1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
#define LED_MODES (STRIPE_MODES + 1)
static const char *const SPEED_NAMES[] = {"25 %",  "50 %",  "75 %",  "100 %",
                                          "150 %", "200 %", "300 %", "400 %"};
static const int32_t SPEED_VALUES[] = {25, 50, 75, 100, 150, 200, 300, 400};

#define COUNT(a) ((uint8_t)(sizeof(a) / sizeof((a)[0])))

static const menu_item_t ITEMS_STRIPE[] = {
    {.label = "Effect",
     .kind = MENU_CHOICE,
     .key = "led2.mode",
     .names = STRIPE_MODES,
     .values = STRIPE_MODE_VALUES,
     .count = COUNT(STRIPE_MODES)},
    {.label = "Colour",
     .kind = MENU_CHOICE,
     .key = "led2.color",
     .names = BL_COLOR_NAMES,
     .values = BL_COLOR_VALUES,
     .count = BL_COLOR_COUNT},
    {.label = "Colour 2",
     .kind = MENU_CHOICE,
     .key = "led2.color2",
     .names = BL_COLOR_NAMES,
     .values = BL_COLOR_VALUES,
     .count = BL_COLOR_COUNT},
    {.label = "Brightness",
     .kind = MENU_INT,
     .percent = true,
     .key = "led2.bright",
     .min = 0,
     .max = 100,
     .step = 10},
    {.label = "Effect speed",
     .kind = MENU_CHOICE,
     .key = "led2.speed",
     .names = SPEED_NAMES,
     .values = SPEED_VALUES,
     .count = COUNT(SPEED_NAMES)},
    {.label = "Against the tubes", .kind = MENU_BOOL, .key = "led2.rev"},
};

static const menu_item_t ITEMS_LIGHT[] = {
    {.label = "Effect",
     .kind = MENU_CHOICE,
     .names = LED_MODES,
     .count = COUNT(STRIPE_MODES) - 1,
     .get = get_effect,
     .set = set_effect},
    {.label = "Colour",
     .kind = MENU_CHOICE,
     .key = "led.color",
     .names = BL_COLOR_NAMES,
     .values = BL_COLOR_VALUES,
     .count = BL_COLOR_COUNT},
    {.label = "Colour 2",
     .kind = MENU_CHOICE,
     .key = "led.color2",
     .names = BL_COLOR_NAMES,
     .values = BL_COLOR_VALUES,
     .count = BL_COLOR_COUNT},
    {.label = "Brightness",
     .kind = MENU_INT,
     .percent = true,
     .min = 0,
     .max = 100,
     .step = 10,
     .get = get_led,
     .set = set_led},
    {.label = "Effect speed",
     .kind = MENU_CHOICE,
     .key = "led.speed",
     .names = SPEED_NAMES,
     .values = SPEED_VALUES,
     .count = COUNT(SPEED_NAMES)},
    {.label = "Reverse direction", .kind = MENU_BOOL, .key = "led.rev"},
    {.label = "Hour chime", .kind = MENU_BOOL, .key = "led.chime"},
    // must stay last: hidden on clocks without a stripe (ui_start)
    {.label = "LED stripe", .kind = MENU_SUB, .sub = ITEMS_STRIPE, .count = COUNT(ITEMS_STRIPE)},
};

static const menu_item_t ITEMS_NIGHT[] = {
    {.label = "Night mode", .kind = MENU_BOOL, .key = "night.on"},
    {.label = "From", .kind = MENU_TIME, .key = "night.start"},
    {.label = "Until", .kind = MENU_TIME, .key = "night.end"},
    {.label = "Display brightness",
     .kind = MENU_INT,
     .percent = true,
     .key = "night.bright",
     .min = 10,
     .max = 100,
     .step = 10},
    {.label = "Backlight brightness",
     .kind = MENU_INT,
     .percent = true,
     .key = "night.led",
     .min = 0,
     .max = 100,
     .step = 10},
    {.label = "Backlight effect",
     .kind = MENU_CHOICE,
     .key = "night.mode",
     .names = NIGHT_MODES,
     .values = STRIPE_MODE_VALUES,
     .count = COUNT(NIGHT_MODES)},
};

static const menu_item_t ITEMS_DISPLAY[] = {
    {.label = "Brightness",
     .kind = MENU_INT,
     .percent = true,
     .min = 10,
     .max = 100,
     .step = 10,
     .get = get_bright,
     .set = set_bright},
    {.label = "Night mode", .kind = MENU_SUB, .sub = ITEMS_NIGHT, .count = COUNT(ITEMS_NIGHT)},
    // off for old IPSTubes without the Q1 transistor (PWM shows no effect);
    // must stay last: hidden on all other boards (ui_start)
    {.label = "Hardware dimming", .kind = MENU_BOOL, .key = "disp.hwdim"},
};

static const char *const DATE_MODES[] = {"Off", "Alternating", "Date only"};
static const char *const DATE_FORMATS[] = {"Day month year", "Month day year", "Year month day"};
static const char *const DATE_EVERY_NAMES[] = {"30 s", "1 min", "2 min", "5 min", "10 min", "1 h"};
static const int32_t DATE_EVERY_VALUES[] = {30, 60, 120, 300, 600, 3600};

static const menu_item_t ITEMS_DATE[] = {
    {.label = "Show date",
     .kind = MENU_CHOICE,
     .key = "date.mode",
     .names = DATE_MODES,
     .count = COUNT(DATE_MODES)},
    {.label = "Format",
     .kind = MENU_CHOICE,
     .key = "date.format",
     .names = DATE_FORMATS,
     .count = COUNT(DATE_FORMATS)},
    {.label = "With year", .kind = MENU_BOOL, .key = "date.year"},
    {.label = "Every",
     .kind = MENU_CHOICE,
     .key = "date.every",
     .names = DATE_EVERY_NAMES,
     .values = DATE_EVERY_VALUES,
     .count = COUNT(DATE_EVERY_NAMES)},
    {.label = "Seconds", .kind = MENU_INT, .key = "date.secs", .min = 1, .max = 60, .step = 1},
};

static const char *const CLOCK_LAYOUTS[] = {"With seconds", "HH:MM left", "HH:MM right"};

static const menu_item_t ITEMS_TIME[] = {
    {.label = "24 hours", .kind = MENU_BOOL, .key = "clock.24h"},
    {.label = "Leading zero", .kind = MENU_BOOL, .key = "clock.lead0"},
    {.label = "Digits",
     .kind = MENU_CHOICE,
     .key = "clock.digits",
     .names = CLOCK_LAYOUTS,
     .count = COUNT(CLOCK_LAYOUTS)},
    {.label = "Colon blinks", .kind = MENU_BOOL, .key = "clock.blink"},
    {.label = "AM/PM", .kind = MENU_BOOL, .key = "clock.ampm"},
    {.label = "Date", .kind = MENU_SUB, .sub = ITEMS_DATE, .count = COUNT(ITEMS_DATE)},
    {.label = "Set time", .kind = MENU_TIME, .get = get_clock, .set = set_clock},
};

static const menu_item_t ITEMS_SYSTEM[] = {
    {.label = "WiFi", .kind = MENU_INFO, .info = info_wifi},
    {.label = "Version", .kind = MENU_INFO, .info = info_version},
    {.label = "Faces", .kind = MENU_INFO, .info = info_faces},
    {.label = "Free memory", .kind = MENU_INFO, .info = info_memory},
};

// index in ITEMS_ROOT
#define ROOT_LIGHT   1
#define ROOT_DISPLAY 2

static menu_item_t ITEMS_ROOT[] = {
    // not const: ui_start() hides what a board cannot do
    {.label = "Clock face", .kind = MENU_FACE},
    {.label = "Backlight", .kind = MENU_SUB, .sub = ITEMS_LIGHT, .count = COUNT(ITEMS_LIGHT)},
    {.label = "Display", .kind = MENU_SUB, .sub = ITEMS_DISPLAY, .count = COUNT(ITEMS_DISPLAY)},
    {.label = "Time", .kind = MENU_SUB, .sub = ITEMS_TIME, .count = COUNT(ITEMS_TIME)},
    {.label = "System", .kind = MENU_SUB, .sub = ITEMS_SYSTEM, .count = COUNT(ITEMS_SYSTEM)},
};

// --- drawing helpers -------------------------------------------------------------------------

/** Hold progress 0..1000 while the button is held towards OK, -1 otherwise. */
static int hold_progress(void)
{
    if (!s.one_button) {
        return -1; // OK is a click of its own button
    }
    if (s.mode == MODE_MENU && !menu_can_ok(&s.menu)) {
        return -1; // e.g. an information entry: holding does nothing
    }
    uint32_t held = input_held_ms(INPUT_BTN_MODE);
    if (held < HOLD_SHOW_MS || held >= s.long_ms) {
        return -1;
    }
    return (int)((held - HOLD_SHOW_MS) * 1000 / (s.long_ms - HOLD_SHOW_MS));
}

/** Height of n lines of characters of height h (line pitch 1.3 h). */
static int block_h(int n, uint16_t h)
{
    return n ? (n - 1) * h * 13 / 10 + h : 0;
}

/** Length of the longest word (words end at spaces and after '-' or '.', as in text_wrap). */
static int longest_word(const char *text)
{
    int best = 0, len = 0;
    for (const char *p = text;; p++) {
        if (*p && *p != ' ') {
            len++;
        }
        if (!*p || *p == ' ' || *p == '-' || *p == '.') {
            best = len > best ? len : best;
            len = 0;
        }
        if (!*p) {
            return best;
        }
    }
}

/**
 * Character height for `text` in width x max_height, at most `max_lines` lines. Fewer lines win
 * as long as the characters stay above 60 % of hmax, and words are only split if nothing else
 * fits at hmin. Fills `lines` / *count for the chosen height.
 */
static uint16_t fit(const char *text, uint16_t width, int max_height, uint16_t hmax, uint16_t hmin,
                    int max_lines, char lines[][TEXT_LINE_MAX + 1], int *count)
{
    int word = longest_word(text);
    for (int allowed = 1; allowed <= max_lines; allowed++) {
        uint16_t floor = allowed < max_lines ? hmax * 6 / 10 : hmin;
        floor = floor < hmin ? hmin : floor;
        for (uint16_t h = hmax; h >= floor && h >= 2; h -= 2) {
            int cols = 1 + (width - text_cell_w(h)) / text_advance(h);
            if (cols < word) {
                continue; // would split a word
            }
            char probe[4][TEXT_LINE_MAX + 1];
            int n = text_wrap(text, cols, probe, 4);
            if (n <= allowed && block_h(n, h) <= max_height) {
                *count = text_wrap(text, cols, lines, max_lines);
                return h;
            }
        }
    }
    int cols = 1 + (width - text_cell_w(hmin)) / text_advance(hmin); // last resort
    *count = text_wrap(text, cols, lines, max_lines);
    return hmin;
}

static void lines_centred(text_scene_t *sc, uint16_t w, int y, uint16_t h, uint16_t color,
                          char lines[][TEXT_LINE_MAX + 1], int n)
{
    for (int i = 0; i < n; i++) {
        text_scene_text_centred(sc, w, y + i * h * 13 / 10, h, color, lines[i]);
    }
}

/** One centred line with the characters [start, start + len) in another colour. */
static void line_with_span(text_scene_t *sc, uint16_t w, int y, uint16_t h, const char *text,
                           size_t start, size_t len, uint16_t color, uint16_t span_color)
{
    size_t n = strlen(text);
    int x = ((int)w - (int)text_width(h, n)) / 2;
    uint16_t adv = text_advance(h);
    char part[TEXT_RUN + 1];
    size_t cuts[] = {0, start, start + len, n};
    for (int i = 0; i < 3; i++) {
        size_t a = cuts[i] > n ? n : cuts[i], b = cuts[i + 1] > n ? n : cuts[i + 1];
        if (b <= a) {
            continue;
        }
        size_t k = b - a > TEXT_RUN ? TEXT_RUN : b - a;
        memcpy(part, text + a, k);
        part[k] = '\0';
        text_scene_text(sc, x + (int)a * adv, y, h, i == 1 ? span_color : color, part);
    }
}

static void show(int col, const text_scene_t *sc)
{
    esp_err_t err = text_scene_show(col, sc);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "panel %d: %s", col, esp_err_to_name(err));
    }
}

static void progress_bar(text_scene_t *sc, uint16_t w, uint16_t h, int progress)
{
    if (progress >= 0) {
        int bw = (w - 20) * progress / 1000;
        text_scene_rect(sc, 10, h - 16, (uint16_t)(bw > 0 ? bw : 1), 6, s.col.edit);
    }
}

/** Value text of entry i as shown: '>' opens a submenu, '<' is Back / Exit. */
static void shown_value(size_t i, char value[MENU_VALUE])
{
    const menu_item_t *it = menu_item_at(&s.menu, i);
    menu_value(&s.menu, i, value);
    if (!it) {
        strlcpy(value, "<", MENU_VALUE);
    } else if (it->kind == MENU_SUB) {
        strlcpy(value, ">", MENU_VALUE);
    }
}

// --- tile view: one entry per panel ----------------------------------------------------------

#define TILE_LABEL_Y   22
#define TILE_VALUE_END 176 // value area ends here, the hint follows
#define TILE_HINT_Y    184

static void tile_entry(text_scene_t *sc, size_t i, bool selected, int progress)
{
    uint16_t w = TEXT_LAYOUT_W, h = TEXT_LAYOUT_H; // scaled by text_scene_show()
    const menu_t *m = &s.menu;
    bool editing = selected && m->editing;
    text_scene_clear(sc, 0x0000);
    if (selected) {
        text_scene_frame(sc, 2, 2, w - 4, h - 4, 3, editing ? s.col.edit : s.col.text);
    }
    char lines[3][TEXT_LINE_MAX + 1];
    int n;
    uint16_t lh = fit(menu_label(m, i), w - 20, 92, 28, 14, 3, lines, &n);
    lines_centred(sc, w, TILE_LABEL_Y, lh, selected && !editing ? s.col.text : s.col.dim, lines, n);
    int top = TILE_LABEL_Y + block_h(n, lh) + 12;

    char value[MENU_VALUE];
    shown_value(i, value);
    uint16_t vh = fit(value, w - 20, TILE_VALUE_END - top, 44, 14, 2, lines, &n);
    int vy = top + (TILE_VALUE_END - top - block_h(n, vh)) / 2;
    size_t start, len;
    if (editing && n == 1 && menu_edit_span(m, &start, &len)) {
        line_with_span(sc, w, vy, vh, lines[0], start, len, s.col.dim, s.col.edit);
    } else {
        lines_centred(sc, w, vy, vh,
                      editing    ? s.col.edit
                      : selected ? s.col.text
                                 : s.col.dim,
                      lines, n);
    }
    if (selected) {
        char h1[MENU_HINT], h2[MENU_HINT], h3[MENU_HINT];
        menu_hint(m, s.keys, h1, h2, h3);
        if (h3[0]) { // three lines, a bit closer (three-button boards)
            text_scene_text_centred(sc, w, TILE_HINT_Y - 4, 14, s.col.dim, h1);
            text_scene_text_centred(sc, w, TILE_HINT_Y + 14, 14, s.col.dim, h2);
            text_scene_text_centred(sc, w, TILE_HINT_Y + 32, 14, s.col.dim, h3);
        } else {
            text_scene_text_centred(sc, w, TILE_HINT_Y, 14, s.col.dim, h1);
            text_scene_text_centred(sc, w, TILE_HINT_Y + 20, 14, s.col.dim, h2);
        }
        progress_bar(sc, w, h, progress);
    }
}

static void tile_title(text_scene_t *sc)
{
    uint16_t w = TEXT_LAYOUT_W;
    text_scene_clear(sc, 0x0000);
    char lines[3][TEXT_LINE_MAX + 1];
    int n;
    uint16_t th = fit(menu_title(&s.menu), w - 20, 100, 30, 14, 3, lines, &n);
    lines_centred(sc, w, 60, th, s.col.text, lines, n);
    text_scene_rect(sc, 20, 60 + block_h(n, th) + 14, w - 40, 3, s.col.dark);
}

static void draw_tiles(void)
{
    const menu_t *m = &s.menu;
    int first = m->depth ? 1 : 0; // a submenu shows its title on the leftmost panel
    size_t slots = TEXT_PANELS - first;
    size_t sel = menu_selected(m), count = menu_entries(m);
    size_t top = sel < slots ? 0 : sel - slots + 1;
    int progress = hold_progress();
    text_scene_t sc;
    if (first) {
        tile_title(&sc);
        show(0, &sc);
    }
    for (size_t k = 0; k < slots; k++) {
        size_t i = top + k;
        if (i < count) {
            tile_entry(&sc, i, i == sel, progress);
        } else {
            text_scene_clear(&sc, 0x0000);
        }
        show(first + (int)k, &sc);
    }
}

// --- strip view: label and value across the panels, one big character per panel ------------

#define STRIP_H      92
#define STRIP_TOP    20
#define STRIP_BOTTOM 128

static void draw_strip(void)
{
    const menu_t *m = &s.menu;
    uint16_t w = TEXT_LAYOUT_W, h = TEXT_LAYOUT_H; // scaled by text_scene_show()
    size_t sel = menu_selected(m);
    char value[MENU_VALUE];
    shown_value(sel, value);
    uint32_t t = now_ms();
    char top[TEXT_PANELS + 1], bottom[TEXT_PANELS + 1];
    text_marquee(menu_label(m, sel), TEXT_PANELS, t, MARQUEE_STEP_MS, top);
    text_marquee(value, TEXT_PANELS, t, MARQUEE_STEP_MS, bottom);
    // the edited part of a value that fits (centred like text_marquee() does)
    size_t start = 0, len = 0, vlen = strlen(value);
    bool span = m->editing && vlen <= TEXT_PANELS && menu_edit_span(m, &start, &len);
    int pad = vlen <= TEXT_PANELS ? (int)(TEXT_PANELS - vlen) / 2 : 0;
    int progress = hold_progress();
    int cx = (w - text_cell_w(STRIP_H)) / 2;
    for (int col = 0; col < TEXT_PANELS; col++) {
        text_scene_t sc;
        text_scene_clear(&sc, 0x0000);
        char c[2] = {top[col], 0};
        text_scene_text(&sc, cx, STRIP_TOP, STRIP_H, m->editing ? s.col.dim : s.col.text, c);
        uint16_t vc = m->editing ? s.col.edit : s.col.dim;
        if (span) {
            int k = col - pad;
            vc = k >= (int)start && k < (int)(start + len) ? s.col.edit : s.col.dim;
        }
        c[0] = bottom[col];
        text_scene_text(&sc, cx, STRIP_BOTTOM, STRIP_H, vc, c);
        if (progress >= 0) { // one bar across all panels
            int fill = (int)w * (progress * TEXT_PANELS - col * 1000) / 1000;
            fill = fill < 0 ? 0 : fill > w ? w : fill;
            if (fill) {
                text_scene_rect(&sc, 0, h - 8, (uint16_t)fill, 5, s.col.edit);
            }
        }
        show(col, &sc);
    }
}

// --- time editor: HH MM on four panels, the field being changed blinks ---------------------

#define TIME_DIGIT_H 132
#define TIME_DIGIT_Y 40

static void draw_time_editor(int field)
{
    const menu_t *m = &s.menu;
    uint16_t w = TEXT_LAYOUT_W, h = TEXT_LAYOUT_H; // scaled by text_scene_show()
    char value[MENU_VALUE];
    menu_value(m, menu_selected(m), value); // "HH:MM"
    const char digits[4] = {value[0], value[1], value[3], value[4]};
    bool on = blink_on();
    int cx = (w - text_cell_w(TIME_DIGIT_H)) / 2;
    for (int col = 0; col < 4; col++) {
        bool active = field == 0 ? col < 2 : col == field + 1;
        text_scene_t sc;
        text_scene_clear(&sc, 0x0000);
        char c[2] = {digits[col], 0};
        uint16_t color = active ? (on ? s.col.edit : s.col.dim) : s.col.dim;
        text_scene_text(&sc, cx, TIME_DIGIT_Y, TIME_DIGIT_H, color, c);
        if (active) { // a bar under the field, steady while the digit blinks
            text_scene_rect(&sc, 16, TIME_DIGIT_Y + TIME_DIGIT_H + 18, w - 32, 6, s.col.edit);
        }
        if (col == 1) { // the colon between hours and minutes, at the panel edge
            text_scene_rect(&sc, w - 8, TIME_DIGIT_Y + 38, 6, 6, s.col.dim);
            text_scene_rect(&sc, w - 8, TIME_DIGIT_Y + TIME_DIGIT_H - 44, 6, 6, s.col.dim);
        }
        show(col, &sc);
    }

    static const char *const FIELD[] = {"Hours", "Tens of minutes", "Minutes"};
    text_scene_t sc;
    text_scene_clear(&sc, 0x0000);
    char lines[3][TEXT_LINE_MAX + 1];
    int n;
    uint16_t lh = fit(menu_label(m, menu_selected(m)), w - 20, 80, 26, 14, 2, lines, &n);
    lines_centred(&sc, w, 40, lh, s.col.text, lines, n);
    uint16_t fh = fit(FIELD[field], w - 20, 70, 22, 14, 2, lines, &n);
    lines_centred(&sc, w, 140, fh, s.col.edit, lines, n);
    show(4, &sc);

    text_scene_clear(&sc, 0x0000);
    char h1[MENU_HINT], h2[MENU_HINT], h3[MENU_HINT];
    menu_hint(m, s.keys, h1, h2, h3);
    text_scene_text_centred(&sc, w, 100, 14, s.col.dim, h1);
    text_scene_text_centred(&sc, w, 124, 14, s.col.dim, h2);
    text_scene_text_centred(&sc, w, 148, 14, s.col.dim, h3);
    progress_bar(&sc, w, h, hold_progress());
    show(5, &sc);
}

// --- face preview: hours and minutes in the face, name and hint beside ----------------------

static void draw_preview(bool in_menu)
{
    update_face();
    struct tm t;
    local_now(&t);
    uint8_t digits[BOARD_NUM_DIGITS];
    clock_digits(&t, cfg_bool("clock.24h", true), cfg_bool("clock.lead0", false), digits);
    for (int col = 0; col < 4; col++) {
        int d = BOARD_NUM_DIGITS - 1 - col; // column 0 = hours tens
        if (s.preview_valid && s.preview_digits[col] == digits[d]) {
            continue;
        }
        uint32_t code = digits[d] == CLOCK_BLANK ? ETF_CODE_BLANK : '0' + digits[d];
        esp_err_t err = faceview_draw(DISPLAY_DIGIT(d), code);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "preview: %s", esp_err_to_name(err));
        }
        s.preview_digits[col] = digits[d];
    }
    s.preview_valid = true;

    uint16_t w = TEXT_LAYOUT_W, h = TEXT_LAYOUT_H; // scaled by text_scene_show()
    text_scene_t sc;
    text_scene_clear(&sc, 0x0000);
    char line[TEXT_LINE_MAX + 1];
    snprintf(line, sizeof(line), "%u / %u", (unsigned)face_position(), (unsigned)s.face_count);
    text_scene_text_centred(&sc, w, 30, 16, s.col.dim, line);
    char lines[3][TEXT_LINE_MAX + 1];
    int n;
    uint16_t vh = fit(s.face, w - 16, 150, 36, 14, 3, lines, &n);
    lines_centred(&sc, w, 130 - block_h(n, vh) / 2, vh, s.col.text, lines, n);
    show(4, &sc);

    text_scene_clear(&sc, 0x0000);
    char h1[MENU_HINT], h2[MENU_HINT], h3[MENU_HINT];
    if (in_menu) {
        menu_hint(&s.menu, s.keys, h1, h2, h3);
    } else {
        strlcpy(h1, s.one_button ? "CLICK: NEXT" : "< > FACE", sizeof(h1));
        strlcpy(h2, s.one_button ? "HOLD: MENU" : "MODE: MENU", sizeof(h2));
        h3[0] = '\0';
    }
    text_scene_text_centred(&sc, w, 100, 14, s.col.dim, h1);
    text_scene_text_centred(&sc, w, 124, 14, s.col.dim, h2);
    text_scene_text_centred(&sc, w, 148, 14, s.col.dim, h3);
    progress_bar(&sc, w, h, in_menu ? hold_progress() : -1);
    show(5, &sc);
}

// --- WiFi setup hint (P4.2) --------------------------------------------------------------------

static bool setup_due(void)
{
    net_status_t st;
    net_get_status(&st);
    return st.ap && st.state != NET_CONNECTED && time(NULL) % SETUP_PERIOD_S < SETUP_SHOW_S;
}

/** One panel of the setup hint: a small caption and a large, fitted text. */
static void setup_panel(int col, const char *caption, const char *text, uint16_t color)
{
    uint16_t w = TEXT_LAYOUT_W;
    text_scene_t sc;
    text_scene_clear(&sc, 0x0000);
    if (caption[0]) {
        text_scene_text_centred(&sc, w, 40, 16, s.col.dim, caption);
    }
    char lines[3][TEXT_LINE_MAX + 1];
    int n;
    uint16_t h = fit(text, w - 16, 140, 34, 14, 3, lines, &n);
    lines_centred(&sc, w, 130 - block_h(n, h) / 2, h, color, lines, n);
    show(col, &sc);
}

static void draw_setup(void)
{
    net_status_t st;
    net_get_status(&st);
    char clients[24];
    snprintf(clients, sizeof(clients), "%u connected", st.ap_clients);
    setup_panel(0, "", "WiFi setup", s.col.text);
    setup_panel(1, "1. join", st.ap_ssid, s.col.edit);
    setup_panel(2, "password", cfg_set_secret("wifi.appass") ? "see notes" : "none", s.col.text);
    setup_panel(3, "2. open", NET_AP_IP, s.col.edit);
    setup_panel(4, "home network", st.ssid[0] ? st.ssid : "not set", s.col.text);
    setup_panel(5, "setup network", clients, s.col.dim);
}

// --- modes -----------------------------------------------------------------------------------

static void set_view(ui_view_t v)
{
    if (s.view != v) {
        s.view = v;
        invalidate_all();
    }
}

static void enter_menu(void)
{
    refresh_faces(); // the list does not change while the menu is open
    menu_env_t env = {.face_at = face_at};
    menu_init(&s.menu, ITEMS_ROOT, COUNT(ITEMS_ROOT), &env);
    s.mode = MODE_MENU;
    input_set_max_clicks(1); // clicks act at once, nothing waits for a double click
    ESP_LOGI(TAG, "menu");
}

static void enter_clock(void)
{
    s.mode = MODE_CLOCK;
    input_set_max_clicks(s.one_button ? 2 : 1);
    ESP_LOGI(TAG, "clock");
}

static void next_face(int dir)
{
    refresh_faces();
    if (!s.face_count) {
        return;
    }
    size_t pos = face_position();
    size_t i = pos ? (pos - 1 + s.face_count + (size_t)dir) % s.face_count : 0;
    cfg_set_str("clock.face", s.faces[i]);
    ESP_LOGI(TAG, "face %s", s.faces[i]);
    if (cfg_int("clock.namems", 2500) > 0) {
        s.mode = MODE_NAME;
    }
}

/** The power button, see clock_power_next(). */
static void power_button(void)
{
    clock_power_t p = {
        .display = cfg_bool("disp.on", true),
        .led = cfg_int("led.mode", 1),
        .led2 = backlight_has_stripe() ? cfg_int("led2.mode", -1) : -1,
        .led_last = cfg_int("led.last", 0),
        .led2_last = cfg_int("led2.last", 0),
    };
    clock_power_next(&p, s.led_level > 0);
    cfg_set_bool("disp.on", p.display);
    cfg_set_int("led.mode", p.led);
    if (backlight_has_stripe()) {
        cfg_set_int("led2.mode", p.led2);
    }
    cfg_set_int("led.last", p.led_last);
    cfg_set_int("led2.last", p.led2_last);
}

static void clock_input(const input_event_t *ev)
{
    bool click = ev->type == INPUT_EV_CLICK, hold = ev->type == INPUT_EV_HOLD;
    if (!s.on) {
        if (click || hold) {
            power_button(); // everything on
        }
        return;
    }
    if (s.one_button) {
        if (ev->button != INPUT_BTN_MODE) {
            return;
        }
        if (hold) {
            enter_menu();
        } else if (click && ev->clicks == 1) {
            next_face(+1);
        } else if (click && ev->clicks == 2) {
            power_button();
        }
        return;
    }
    if (ev->button == INPUT_BTN_MODE && (click || hold)) {
        enter_menu();
    } else if ((ev->button == INPUT_BTN_LEFT || ev->button == INPUT_BTN_RIGHT) && click) {
        next_face(ev->button == INPUT_BTN_RIGHT ? +1 : -1);
    } else if ((ev->button == INPUT_BTN_POWER && click) ||
               (s.keys == MENU_KEYS_THREE && ev->button == INPUT_BTN_LEFT && hold)) {
        power_button();
    }
}

// --- factory reset at power-on (P5.6) -----------------------------------------------------------

static void draw_reset(int left)
{
    if (s.view == VIEW_RESET && left == s.reset_left) {
        return;
    }
    set_view(VIEW_RESET);
    s.reset_left = left;
    char secs[8];
    snprintf(secs, sizeof(secs), "%d", left);
    uint16_t warn = rgb565(0xFF4020);
    setup_panel(0, "", "Factory reset", warn);
    setup_panel(1, "keep holding", secs, s.col.edit);
    setup_panel(2, "", "All settings", s.col.text);
    setup_panel(3, "", "and WiFi", s.col.text);
    setup_panel(4, "", "are erased", s.col.text);
    setup_panel(5, "", "Release to cancel", s.col.dim);
}

/** RESET mode, called every tick: cancel on release, reset after FACTORY_HOLD_MS. */
static void reset_tick(void)
{
    uint32_t held = input_held_ms(INPUT_BTN_MODE);
    if (held == 0) {
        ESP_LOGI(TAG, "factory reset cancelled");
        enter_clock();
        return;
    }
    if (held < FACTORY_HOLD_MS) {
        draw_reset((int)((FACTORY_HOLD_MS - held + 999) / 1000));
        return;
    }
    setup_panel(1, "", "Resetting", s.col.edit);
    esp_err_t err = factory_reset(false);
    ESP_LOGW(TAG, "factory reset: %s - restarting", esp_err_to_name(err));
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_restart();
}

static void handle(const input_event_t *ev)
{
    s.last_input_us = esp_timer_get_time();
    if (s.mode == MODE_RESET) {
        return; // the held button belongs to the countdown
    }
    if (s.mode == MODE_MENU) {
        if (menu_event(&s.menu, menu_action(ev, s.keys)) == MENU_LEAVE) {
            enter_clock();
        }
    } else {
        clock_input(ev);
    }
    update_levels_now(); // brightness changes in the menu act at once
}

/** In the menu no digits change: light up one tube after the other, so the effect can be seen. */
static void preview_digit_flash(void)
{
    if (cfg_int(effect_key(), 1) == BL_MODE_DIGIT_FLASH ||
        cfg_int("led2.mode", -1) == BL_MODE_DIGIT_FLASH) {
        backlight_digits_changed(1u << s.flash_tube);
        s.flash_tube = (s.flash_tube + 1) % BOARD_NUM_DIGITS;
    }
}

static void draw(bool new_second)
{
    if (!s.on) { // switched off, maybe from Home Assistant while the menu was open
        if (s.mode != MODE_CLOCK) {
            enter_clock();
        }
        return;
    }
    load_colors();
    if (new_second && s.mode == MODE_MENU) {
        preview_digit_flash();
    }
    if (s.mode == MODE_RESET) {
        reset_tick();
    } else if (s.mode == MODE_MENU && menu_choosing_face(&s.menu)) {
        set_view(VIEW_PREVIEW);
        draw_preview(true);
    } else if (s.mode == MODE_MENU && menu_time_field(&s.menu) >= 0) {
        set_view(VIEW_TIME);
        draw_time_editor(menu_time_field(&s.menu));
    } else if (s.mode == MODE_MENU) {
        int style = cfg_int("menu.style", STYLE_TILES);
        if (style != s.style) {
            s.style = style;
            invalidate_all();
        }
        set_view(VIEW_MENU);
        if (style == STYLE_STRIP) {
            draw_strip();
        } else {
            draw_tiles();
        }
    } else if (s.mode == MODE_NAME) {
        set_view(VIEW_PREVIEW);
        draw_preview(false);
    } else if (setup_due()) {
        set_view(VIEW_SETUP);
        draw_setup();
    } else {
        bool fresh = s.view != VIEW_CLOCK;
        set_view(VIEW_CLOCK);
        if (new_second || fresh || s.face[0] == '\0') {
            update_face();
            struct tm t;
            local_now(&t);
            uint8_t digits[BOARD_NUM_DIGITS];
            if (clock_date_shown(&t, (clock_date_mode_t)cfg_int("date.mode", CLOCK_DATE_OFF),
                                 cfg_int("date.every", 60), cfg_int("date.secs", 5))) {
                clock_date_digits(&t, (clock_date_format_t)cfg_int("date.format", CLOCK_DATE_DMY),
                                  cfg_bool("date.year", true), digits);
            } else {
                const clock_style_t style = {
                    .layout = (clock_layout_t)cfg_int("clock.digits", CLOCK_LAYOUT_SECONDS),
                    .h24 = cfg_bool("clock.24h", true),
                    .leading_zero = cfg_bool("clock.lead0", false),
                    .blink = cfg_bool("clock.blink", true),
                    .ampm = cfg_bool("clock.ampm", true),
                };
                clock_time_digits(&t, &style, digits);
            }
            uint32_t changed = 0;
            for (int d = 0; d < BOARD_NUM_DIGITS; d++) {
                // a blinking colon is no new digit
                if (digits[d] != CLOCK_COLON && s.shown_digits[d] != CLOCK_COLON) {
                    changed |= (uint32_t)(digits[d] != s.shown_digits[d]) << d;
                }
                s.shown_digits[d] = digits[d];
            }
            if (changed && !fresh) {
                backlight_digits_changed(changed); // digit flash effect
            }
            esp_err_t err = faceview_show(digits);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "draw: %s", esp_err_to_name(err));
            }
        }
    }
}

/**
 * Time to wait for input: until the next second begins, at most TICK_MS. A fixed tick would show
 * the new second up to TICK_MS late, by a different amount each time (seen on the blinking colon).
 */
static TickType_t ticks_to_wait(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    int ms = 1000 - (int)(tv.tv_usec / 1000);
    if (ms > TICK_MS) {
        ms = TICK_MS;
    }
    return (TickType_t)((ms + portTICK_PERIOD_MS - 1) / portTICK_PERIOD_MS); // never 0
}

static void ui_task(void *unused)
{
    time_t last = 0;
    for (;;) {
        input_event_t ev;
        if (xQueueReceive(s.events, &ev, ticks_to_wait()) == pdTRUE) {
            handle(&ev);
            while (xQueueReceive(s.events, &ev, 0) == pdTRUE) {
                handle(&ev);
            }
        }
        int64_t idle_ms = (esp_timer_get_time() - s.last_input_us) / 1000;
        if (s.mode == MODE_MENU && idle_ms > cfg_int("menu.timeout", 30) * 1000LL) {
            menu_cancel(&s.menu); // an unfinished change is undone
            enter_clock();
        } else if (s.mode == MODE_NAME && idle_ms > cfg_int("clock.namems", 2500)) {
            enter_clock();
        }
        time_t now = time(NULL);
        bool new_second = now != last;
        if (new_second) {
            last = now;
            struct tm t;
            localtime_r(&now, &t);
            update_levels(&t);
        }
        draw(new_second);
    }
}

void ui_input(const input_event_t *ev)
{
    if (s.events && xQueueSend(s.events, ev, 0) != pdTRUE) {
        ESP_LOGW(TAG, "input queue full");
    }
}

esp_err_t ui_start(void)
{
    const board_profile_t *board = board_get_active();
    s.one_button = !board || board->input.type == BOARD_INPUT_ONE_BUTTON;
    s.keys = s.one_button ? MENU_KEYS_ONE
             : board->input.type == BOARD_INPUT_BUTTONS && board->input.power == BOARD_PIN_NONE
                 ? MENU_KEYS_THREE
                 : MENU_KEYS_FOUR;
    const input_timing_t timing = INPUT_TIMING_DEFAULT;
    s.long_ms = timing.long_ms;
    if (!board || !board->dim.optional) { // "Hardware dimming" (the last display entry)
        ITEMS_ROOT[ROOT_DISPLAY].count = COUNT(ITEMS_DISPLAY) - 1;
    }
    if (!backlight_has_stripe()) { // "LED stripe" (the last light entry) would change nothing
        ITEMS_ROOT[ROOT_LIGHT].count = COUNT(ITEMS_LIGHT) - 1;
    }
    s.style = -1;
    s.events = xQueueCreate(8, sizeof(input_event_t));
    if (!s.events) {
        return ESP_ERR_NO_MEM;
    }
    enter_clock();
    s.on = s.was_on = true;
    if (esp_reset_reason() == ESP_RST_POWERON && !cfg_bool("disp.on", true)) {
        power_button(); // plugged in: a dark clock would look broken
    }
    if (input_held_ms(INPUT_BTN_MODE) > 0) { // held since power-on
        ESP_LOGW(TAG, "mode button held at start: factory reset in %d s unless released",
                 FACTORY_HOLD_MS / 1000);
        s.mode = MODE_RESET;
    }
    return xTaskCreate(ui_task, "ui", 6144, NULL, 4, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
