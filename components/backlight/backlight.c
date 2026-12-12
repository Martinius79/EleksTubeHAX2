// SPDX-License-Identifier: GPL-3.0-or-later
// Backlight driver: WS2812 via RMT (espressif/led_strip), follows the led.* settings.

#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "backlight.h"
#include "config.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/rmt_ll.h"
#include "led_strip.h"
#include "soc/soc_caps.h"

static const char *TAG = "backlight";

#define FRAME_MS 25

static struct {
    led_strip_handle_t strip;
    int count;
    bool reversed;
    volatile int level_override; // -1 = use setting
    bl_rgb_t *frame;
    bl_rgb_t *sent;                        // last frame sent to the LEDs
    volatile int64_t changed_ms[BL_TUBES]; // when digit d last changed (esp_timer ms)
} s = {.level_override = -1};

void backlight_set_level(int level)
{
    s.level_override = level < 0 ? -1 : (level > 255 ? 255 : level);
}

void backlight_digits_changed(uint32_t mask)
{
    int64_t now = esp_timer_get_time() / 1000;
    for (int d = 0; d < BL_TUBES; d++) {
        if (mask & (1u << d)) {
            s.changed_ms[d] = now;
        }
    }
}

/** Local time in ms after midnight, -1 while the clock has no time yet. */
static int32_t day_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    struct tm t;
    time_t secs = tv.tv_sec;
    localtime_r(&secs, &t);
    if (t.tm_year < 2024 - 1900) {
        return -1;
    }
    return ((t.tm_hour * 60 + t.tm_min) * 60 + t.tm_sec) * 1000 + (int32_t)(tv.tv_usec / 1000);
}

static void backlight_task(void *unused)
{
    for (;;) {
        int32_t mode = BL_MODE_CONSTANT, color = 0xFF6000, bright = 128;
        int32_t rainbow = BL_RAINBOW_PERIOD_MS, pulse = 30, breath = 12, color2 = 0xFF0040;
        bool chime = false;
        cfg_get_int("led.mode", &mode);
        cfg_get_int("led.color2", &color2);
        cfg_get_bool("led.chime", &chime);
        cfg_get_int("led.color", &color);
        cfg_get_int("led.bright", &bright);
        cfg_get_int("led.rainbow", &rainbow);
        cfg_get_int("led.pulse", &pulse);   // per minute
        cfg_get_int("led.breath", &breath); // per minute
        bl_params_t p = {.mode = (bl_mode_t)mode,
                         .color = (uint32_t)color,
                         .brightness = (uint8_t)(s.level_override >= 0 ? s.level_override : bright),
                         .reversed = s.reversed,
                         .rainbow_ms = (uint32_t)rainbow,
                         .pulse_ms = pulse > 0 ? 60000u / (uint32_t)pulse : 0,
                         .breath_ms = breath > 0 ? 60000u / (uint32_t)breath : 0,
                         .color2 = (uint32_t)color2,
                         .day_ms = day_ms(),
                         .chime = chime};
        int64_t now = esp_timer_get_time() / 1000;
        for (int d = 0; d < BL_TUBES; d++) {
            int64_t age = s.changed_ms[d] ? now - s.changed_ms[d] : INT32_MAX;
            p.digit_age_ms[d] = age > INT32_MAX ? INT32_MAX : (uint32_t)age;
        }
        bl_render(&p, (uint32_t)now, s.count, s.frame);
        // WS2812s keep their colour: send only changes (a constant colour is sent once), so a
        // disturbed transmission cannot show as flicker again and again
        if (memcmp(s.frame, s.sent, (size_t)s.count * sizeof(bl_rgb_t)) != 0) {
            for (int i = 0; i < s.count; i++) {
                led_strip_set_pixel(s.strip, i, s.frame[i].r, s.frame[i].g, s.frame[i].b);
            }
            if (led_strip_refresh(s.strip) == ESP_OK) {
                memcpy(s.sent, s.frame, (size_t)s.count * sizeof(bl_rgb_t));
            }
        }
        vTaskDelay(pdMS_TO_TICKS(FRAME_MS));
    }
}

esp_err_t backlight_start(const board_profile_t *board)
{
    ESP_RETURN_ON_FALSE(board, ESP_ERR_INVALID_ARG, TAG, "board");
    if (board->leds.pin == BOARD_PIN_NONE || board->leds.count == 0) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    // led.count: LEDs on the data line, e.g. an IPSTube with the 34-LED stripe (0: board value)
    int32_t count = 0;
    cfg_get_int("led.count", &count);
    s.count = count > 0 ? (int)count : board->leds.count;
    s.reversed = board->digits_reversed;
    s.frame = calloc((size_t)s.count, sizeof(bl_rgb_t));
    s.sent = calloc((size_t)s.count, sizeof(bl_rgb_t));
    ESP_RETURN_ON_FALSE(s.frame && s.sent, ESP_ERR_NO_MEM, TAG, "frame");
    memset(s.sent, 0xFF, (size_t)s.count * sizeof(bl_rgb_t)); // first frame is always sent
    led_strip_config_t strip_cfg = {
        .strip_gpio_num = board->leds.pin,
        .max_leds = (uint32_t)s.count,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };
    // RMT memory for the whole frame (24 symbols per LED), so the transmission needs no refill
    // interrupt: a late refill (WiFi / flash activity) corrupted the bits of the later LEDs and
    // made them flicker. A long stripe may not fit the chip's RMT memory: then take the largest
    // size that can be allocated (fewer, less urgent refills), at last the default.
    size_t block = SOC_RMT_MEM_WORDS_PER_CHANNEL;
    size_t symbols = ((size_t)s.count * 24 + block - 1) / block * block;
    if (symbols > RMT_LL_TX_CANDIDATES_PER_INST * block) { // more than the chip has
        symbols = RMT_LL_TX_CANDIDATES_PER_INST * block;
    }
    led_strip_rmt_config_t rmt_cfg = {
        .resolution_hz = 10 * 1000 * 1000,
        .mem_block_symbols = symbols,
    };
    esp_err_t err;
    while ((err = led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s.strip)) != ESP_OK &&
           rmt_cfg.mem_block_symbols > block) {
        rmt_cfg.mem_block_symbols -= block;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "no RMT memory for %u symbols, using the default",
                 (unsigned)rmt_cfg.mem_block_symbols);
        rmt_cfg.mem_block_symbols = 0;
        ESP_RETURN_ON_ERROR(led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s.strip), TAG, "strip");
    }
    BaseType_t ok = xTaskCreate(backlight_task, "backlight", 3072, NULL, 3, NULL);
    ESP_LOGI(TAG, "%d LEDs on GPIO%d, RMT memory %u symbols", s.count, board->leds.pin,
             (unsigned)rmt_cfg.mem_block_symbols);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
