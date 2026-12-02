// SPDX-License-Identifier: GPL-3.0-or-later
// User interface: one task owns the displays and switches between the modes
//   CLOCK - time -> digits -> face glyphs
//   MENU  - settings menu as text (components/menu, components/text)
// Night levels for displays and backlight are applied in every mode.
//
// Buttons in the clock: hold = menu, click = next backlight effect, double click = 12/24 h,
// triple click = leading zero. Menu gestures: see menu.h.

#include "ui.h"

#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "backlight.h"
#include "clock.h"
#include "config.h"
#include "display.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "faceview.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "hwclock.h"
#include "menu.h"
#include "text.h"
#include "timekeeping.h"

static const char *TAG = "ui";

#define TICK_MS         50
#define MENU_TIMEOUT_MS 30000
#define MAX_FACES       48

// RGB565 colours of the menu rows
#define COLOR_DIM    0x8200 // amber, dimmed
#define COLOR_BRIGHT 0xFD06 // amber
#define COLOR_EDIT   0xFFFF // value being edited

typedef enum {
    MODE_CLOCK,
    MODE_MENU,
} ui_mode_t;

static struct {
    QueueHandle_t events;
    ui_mode_t mode;
    clock_night_t night;
    char face[CFG_STR_MAX];
    menu_t menu;
    int64_t last_input_us;
    char faces[MAX_FACES][CFG_STR_MAX];
    size_t face_count;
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

// --- levels and face -------------------------------------------------------------------------

static void update_levels(const struct tm *t)
{
    clock_night_cfg_t nc = {
        .enabled = cfg_bool("night.on", false),
        .start = cfg_int("night.start", 22 * 60),
        .end = cfg_int("night.end", 7 * 60),
        .day = {.display = (uint8_t)cfg_int("disp.bright", 255),
                .backlight = (uint8_t)cfg_int("led.bright", 128)},
        .night = {.display = (uint8_t)cfg_int("night.bright", 40),
                  .backlight = (uint8_t)cfg_int("night.led", 20)},
    };
    clock_levels_t lv;
    if (clock_night_update(&s.night, &nc, clock_minute_of_day(t), &lv)) {
        ESP_LOGI(TAG, "%s: display %u, backlight %u", s.night.night ? "night" : "day", lv.display,
                 lv.backlight);
    }
    backlight_set_level(lv.backlight);
    bool redraw;
    esp_err_t err = display_set_brightness(lv.display, cfg_bool("disp.hwdim", true), &redraw);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "brightness: %s", esp_err_to_name(err));
    } else if (redraw) {
        faceview_invalidate();
        text_invalidate();
    }
}

static void update_levels_now(void)
{
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    update_levels(&t);
}

/** Load the face of the settings if it changed. */
static void update_face(void)
{
    char want[CFG_STR_MAX];
    if (cfg_get_str("clock.face", want, sizeof(want)) == ESP_OK && strcmp(want, s.face) != 0) {
        strlcpy(s.face, want, sizeof(s.face));
        faceview_load(want); // on error the fallback stays until the setting changes
    }
}

// --- menu ------------------------------------------------------------------------------------

/** Brightness settings of the current period (day or night). */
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

static int32_t get_time_part(void *ctx)
{
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    return ctx == (void *)1 ? t.tm_min : t.tm_hour;
}

static esp_err_t set_time_part(void *ctx, int32_t v)
{
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    if (ctx == (void *)1) {
        t.tm_min = v;
        t.tm_sec = 0;
    } else {
        t.tm_hour = v;
    }
    t.tm_isdst = -1;
    time_t utc = mktime(&t);
    struct timeval tv = {.tv_sec = utc};
    settimeofday(&tv, NULL);
    tk_set_source(TK_SOURCE_MANUAL, utc);
    esp_err_t err = hwclock_set(utc);
    return err == ESP_ERR_NOT_SUPPORTED ? ESP_OK : err;
}

// The menu passes env.ctx to get/set; the time items need to know hour or minute, so they get
// their own small wrappers.
static int32_t get_hour(void *ctx)
{
    return get_time_part((void *)0);
}

static esp_err_t set_hour(void *ctx, int32_t v)
{
    return set_time_part((void *)0, v);
}

static int32_t get_minute(void *ctx)
{
    return get_time_part((void *)1);
}

static esp_err_t set_minute(void *ctx, int32_t v)
{
    return set_time_part((void *)1, v);
}

static const char *const LED_MODES[] = {"OFF", "ON", "RAINBW", "PULSE", "BREATH"};
static const char *const COLOR_NAMES[] = {"ORANGE", "RED",  "YELLOW", "GREEN",
                                          "CYAN",   "BLUE", "PURPLE", "WHITE"};
static const int32_t COLOR_VALUES[] = {0xFF6000, 0xFF0000, 0xFFC000, 0x00FF00,
                                       0x00FFFF, 0x0000FF, 0x8000FF, 0xFFFFFF};

static const menu_item_t ITEMS[] = {
    {.label = "FACE", .kind = MENU_FACE},
    {.label = "BRIGHT",
     .kind = MENU_INT,
     .min = 10,
     .max = 255,
     .step = 5,
     .fast = 25,
     .get = get_bright,
     .set = set_bright},
    {.label = "24H", .kind = MENU_BOOL, .key = "clock.24h"},
    {.label = "LEAD 0", .kind = MENU_BOOL, .key = "clock.lead0"},
    {.label = "LED", .kind = MENU_CHOICE, .key = "led.mode", .names = LED_MODES, .count = 5},
    {.label = "LED BR",
     .kind = MENU_INT,
     .min = 0,
     .max = 255,
     .step = 5,
     .fast = 25,
     .get = get_led,
     .set = set_led},
    {.label = "COLOR",
     .kind = MENU_CHOICE,
     .key = "led.color",
     .names = COLOR_NAMES,
     .values = COLOR_VALUES,
     .count = 8},
    {.label = "NIGHT", .kind = MENU_BOOL, .key = "night.on"},
    {.label = "N FROM",
     .kind = MENU_TIME,
     .key = "night.start",
     .min = 0,
     .max = 24 * 60 - 1,
     .step = 15,
     .fast = 60,
     .wrap = true},
    {.label = "N TO",
     .kind = MENU_TIME,
     .key = "night.end",
     .min = 0,
     .max = 24 * 60 - 1,
     .step = 15,
     .fast = 60,
     .wrap = true},
    {.label = "N BRIG",
     .kind = MENU_INT,
     .key = "night.bright",
     .min = 10,
     .max = 255,
     .step = 5,
     .fast = 25},
    {.label = "N LED",
     .kind = MENU_INT,
     .key = "night.led",
     .min = 0,
     .max = 255,
     .step = 5,
     .fast = 25},
    {.label = "HOUR",
     .kind = MENU_INT,
     .min = 0,
     .max = 23,
     .wrap = true,
     .get = get_hour,
     .set = set_hour},
    {.label = "MINUTE",
     .kind = MENU_INT,
     .min = 0,
     .max = 59,
     .fast = 10,
     .wrap = true,
     .get = get_minute,
     .set = set_minute},
    {.label = "EXIT", .kind = MENU_EXIT},
};

static void collect_face(const char *name, void *ctx)
{
    if (s.face_count < MAX_FACES) {
        strlcpy(s.faces[s.face_count++], name, CFG_STR_MAX);
    }
}

static const char *face_at(void *ctx, size_t index)
{
    return index < s.face_count ? s.faces[index] : NULL;
}

static void enter_menu(void)
{
    s.face_count = 0;
    faceview_list(collect_face, NULL); // the list does not change while the menu is open
    menu_env_t env = {.face_at = face_at};
    menu_init(&s.menu, ITEMS, sizeof(ITEMS) / sizeof(ITEMS[0]), &env);
    s.mode = MODE_MENU;
    text_invalidate();
    ESP_LOGI(TAG, "menu");
}

static void leave_menu(void)
{
    s.mode = MODE_CLOCK;
    faceview_invalidate();
    ESP_LOGI(TAG, "clock");
}

static void draw_menu(void)
{
    text_screen_t scr;
    menu_text(&s.menu, scr.top, scr.bottom);
    scr.top_color = s.menu.editing ? COLOR_DIM : COLOR_BRIGHT;
    scr.bottom_color = s.menu.editing ? COLOR_EDIT : COLOR_DIM;
    esp_err_t err = text_show(&scr);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "menu: %s", esp_err_to_name(err));
        text_invalidate();
    }
}

// --- events and task -------------------------------------------------------------------------

static void clock_input(const input_event_t *ev)
{
    if (ev->type == INPUT_EV_HOLD && ev->clicks == 1) {
        enter_menu();
    } else if (ev->type == INPUT_EV_CLICK && ev->clicks == 1) {
        int mode = (cfg_int("led.mode", 1) + 1) % 5;
        cfg_set_int("led.mode", mode);
        ESP_LOGI(TAG, "backlight effect %d", mode);
    } else if (ev->type == INPUT_EV_CLICK && ev->clicks == 2) {
        cfg_set_bool("clock.24h", !cfg_bool("clock.24h", true));
        faceview_invalidate();
    } else if (ev->type == INPUT_EV_CLICK && ev->clicks == 3) {
        cfg_set_bool("clock.lead0", !cfg_bool("clock.lead0", false));
        faceview_invalidate();
    }
}

static void handle(const input_event_t *ev)
{
    s.last_input_us = esp_timer_get_time();
    if (s.mode == MODE_CLOCK) {
        clock_input(ev);
    } else if (menu_event(&s.menu, ev) == MENU_LEAVE) {
        leave_menu();
    }
    update_levels_now(); // brightness changes in the menu act at once
}

static void ui_task(void *unused)
{
    time_t last = 0;
    for (;;) {
        input_event_t ev;
        if (xQueueReceive(s.events, &ev, pdMS_TO_TICKS(TICK_MS)) == pdTRUE) {
            handle(&ev);
            while (xQueueReceive(s.events, &ev, 0) == pdTRUE) {
                handle(&ev);
            }
        }
        if (s.mode == MODE_MENU &&
            esp_timer_get_time() - s.last_input_us > MENU_TIMEOUT_MS * 1000LL) {
            leave_menu();
        }
        time_t now = time(NULL);
        bool new_second = now != last;
        if (new_second) {
            last = now;
            struct tm t;
            localtime_r(&now, &t);
            update_levels(&t);
        }
        if (s.mode == MODE_MENU) {
            draw_menu(); // redraws only changed panels
        } else if (new_second || s.face[0] == '\0') {
            update_face();
            struct tm t;
            localtime_r(&now, &t);
            uint8_t digits[BOARD_NUM_DIGITS];
            clock_digits(&t, cfg_bool("clock.24h", true), cfg_bool("clock.lead0", false), digits);
            esp_err_t err = faceview_show(digits);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "draw: %s", esp_err_to_name(err));
            }
        }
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
    s.events = xQueueCreate(8, sizeof(input_event_t));
    if (!s.events) {
        return ESP_ERR_NO_MEM;
    }
    return xTaskCreate(ui_task, "ui", 6144, NULL, 4, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
