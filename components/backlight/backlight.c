// SPDX-License-Identifier: GPL-3.0-or-later
// Backlight driver: WS2812 via RMT or SPI (espressif/led_strip), follows the led.* settings.

#include <stdio.h>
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

bool backlight_has_stripe(void)
{
    return s.count > BL_TUBES;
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

static int32_t zone_int(const char *prefix, const char *name, int32_t fallback)
{
    char key[CFG_KEY_MAX + 1];
    snprintf(key, sizeof(key), "%s.%s", prefix, name);
    cfg_get_int(key, &fallback);
    return fallback;
}

/** Effect settings of a zone: "led" (tubes) or "led2" (stripe). */
static bl_zone_t read_zone(const char *prefix)
{
    char key[CFG_KEY_MAX + 1];
    bl_zone_t z = {
        .mode = (bl_mode_t)zone_int(prefix, "mode", BL_MODE_CONSTANT),
        .color = (uint32_t)zone_int(prefix, "color", 0xFF6000),
        .color2 = (uint32_t)zone_int(prefix, "color2", 0xFF0000),
        .brightness = (uint8_t)zone_int(prefix, "bright", 128),
        .speed = (uint16_t)zone_int(prefix, "speed", 100),
    };
    snprintf(key, sizeof(key), "%s.rev", prefix);
    cfg_get_bool(key, &z.reversed);
    return z;
}

static void backlight_task(void *unused)
{
    for (;;) {
        int32_t rainbow = BL_RAINBOW_PERIOD_MS, pulse = 30, breath = 12;
        bl_params_t p = {.wired_reversed = s.reversed, .day_ms = day_ms()};
        p.tubes = read_zone("led");
        if (s.level_override >= 0) {
            p.tubes.brightness = (uint8_t)s.level_override;
        }
        if (s.count > BL_TUBES) {
            p.stripe = read_zone("led2");
            // relative to the tubes, so the night level dims both
            p.stripe.brightness = (uint8_t)((p.stripe.brightness * p.tubes.brightness + 127) / 255);
            p.stripe.reversed = p.stripe.reversed != p.tubes.reversed;
        }
        cfg_get_bool("led.chime", &p.chime);
        cfg_get_int("led.rainbow", &rainbow);
        cfg_get_int("led.pulse", &pulse);   // per minute
        cfg_get_int("led.breath", &breath); // per minute
        p.rainbow_ms = (uint32_t)rainbow;
        p.pulse_ms = pulse > 0 ? 60000u / (uint32_t)pulse : 0;
        p.breath_ms = breath > 0 ? 60000u / (uint32_t)breath : 0;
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

/**
 * The whole frame must be in hardware before it starts. A refill interrupt waits while the flash
 * is read (a new digit every second) or WiFi is busy; the LEDs behind the refill then get wrong
 * bits and keep the wrong colours until the next change.
 */
static esp_err_t open_strip(const led_strip_config_t *cfg)
{
    const size_t block = SOC_RMT_MEM_WORDS_PER_CHANNEL;
    size_t symbols = ((size_t)s.count * 24 + block - 1) / block * block;
    led_strip_rmt_config_t rmt_cfg = {.resolution_hz = 10 * 1000 * 1000,
                                      .mem_block_symbols = symbols};
    if (symbols <= RMT_LL_TX_CANDIDATES_PER_INST * block &&
        led_strip_new_rmt_device(cfg, &rmt_cfg, &s.strip) == ESP_OK) {
        return ESP_OK;
    }
#if SOC_SPI_PERIPH_NUM > 2 // a stripe does not fit into RMT memory: DMA on the bus no panel uses
    const led_strip_spi_config_t spi_cfg = {.spi_bus = SPI3_HOST, .flags.with_dma = true};
    if (led_strip_new_spi_device(cfg, &spi_cfg, &s.strip) == ESP_OK) {
        ESP_LOGI(TAG, "LEDs driven by SPI with DMA");
        return ESP_OK;
    }
#endif
    ESP_LOGI(TAG, "LED data needs refills");
    // ESP32-C3: no third SPI bus. The largest RMT memory means few refills, the last one late
    esp_err_t err = ESP_ERR_NO_MEM;
    size_t most = RMT_LL_TX_CANDIDATES_PER_INST * block;
    for (symbols = symbols < most ? symbols : most; err != ESP_OK && symbols; symbols -= block) {
        rmt_cfg.mem_block_symbols = symbols;
        err = led_strip_new_rmt_device(cfg, &rmt_cfg, &s.strip);
    }
    return err;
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
    ESP_RETURN_ON_ERROR(open_strip(&strip_cfg), TAG, "strip");
    BaseType_t ok = xTaskCreate(backlight_task, "backlight", 3072, NULL, 3, NULL);
    ESP_LOGI(TAG, "%d LEDs on GPIO%d", s.count, board->leds.pin);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
