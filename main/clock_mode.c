// SPDX-License-Identifier: GPL-3.0-or-later
// Clock mode: time -> digits -> face glyphs, night levels for the backlight.
//
// Provisional buttons until the menu exists (P3.8): click = next backlight effect,
// double click = 12/24 h, triple click = leading zero, hold = backlight on/off.

#include "clock_mode.h"

#include <time.h>

#include "backlight.h"
#include "clock.h"
#include "config.h"
#include "esp_log.h"
#include "faceview.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "clock";

#define TICK_MS 50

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

static void update_night(clock_night_t *night, const struct tm *t)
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
    if (clock_night_update(night, &nc, clock_minute_of_day(t), &lv)) {
        ESP_LOGI(TAG, "%s: display %u, backlight %u", night->night ? "night" : "day", lv.display,
                 lv.backlight);
    }
    backlight_set_level(lv.backlight); // display dimming follows with P2.8
}

static void clock_task(void *unused)
{
    time_t last = 0;
    int last_minute = -1;
    clock_night_t night = {0};
    for (;;) {
        time_t now = time(NULL);
        if (now != last) {
            last = now;
            struct tm t;
            localtime_r(&now, &t);
            uint8_t digits[BOARD_NUM_DIGITS];
            clock_digits(&t, cfg_bool("clock.24h", true), cfg_bool("clock.lead0", false), digits);
            esp_err_t err = faceview_show(digits);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "draw: %s", esp_err_to_name(err));
            }
            if (t.tm_min != last_minute) {
                last_minute = t.tm_min;
                update_night(&night, &t);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
    }
}

void clock_mode_input(const input_event_t *ev)
{
    if (ev->type == INPUT_EV_CLICK && ev->clicks == 1) {
        int mode = (cfg_int("led.mode", 1) + 1) % 5;
        cfg_set_int("led.mode", mode);
        ESP_LOGI(TAG, "backlight effect %d", mode);
    } else if (ev->type == INPUT_EV_CLICK && ev->clicks == 2) {
        cfg_set_bool("clock.24h", !cfg_bool("clock.24h", true));
        faceview_invalidate();
    } else if (ev->type == INPUT_EV_CLICK && ev->clicks == 3) {
        cfg_set_bool("clock.lead0", !cfg_bool("clock.lead0", false));
        faceview_invalidate();
    } else if (ev->type == INPUT_EV_HOLD && ev->clicks == 1) {
        int mode = cfg_int("led.mode", 1);
        cfg_set_int("led.mode", mode == 0 ? 1 : 0);
    }
}

esp_err_t clock_mode_start(void)
{
    return xTaskCreate(clock_task, "clock", 4096, NULL, 4, NULL) == pdPASS ? ESP_OK
                                                                           : ESP_ERR_NO_MEM;
}
