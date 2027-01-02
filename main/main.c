// SPDX-License-Identifier: GPL-3.0-or-later
// EleksTubeHAX2 - firmware entry point.

#include <string.h>

#include "api.h"
#include "backlight.h"
#include "board.h"
#include "cli.h"
#include "config.h"
#include "display.h"
#include "driver/gpio.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_core_dump.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "faces.h"
#include "faceview.h"
#include "hwclock.h"
#include "input.h"
#include "logbuf.h"
#include "mqtt_ha.h"
#include "net.h"
#include "nvs_flash.h"
#include "ota.h"
#include "safemode.h"
#include "storage.h"
#include "timekeeping.h"
#include "ui.h"
#include "update.h"
#include "watchdog.h"

static const char *TAG = "main";

#define OTA_CONFIRM_MS  30000  // a new firmware must run this long without a reset ...
#define OTA_ROLLBACK_MS 180000 // ... and be healthy (WiFi back if set up) before this, or roll back

static bool s_started; // display, clock and REST API started

/** A new firmware is kept only if it works and can still be reached for the next update. */
static bool firmware_healthy(void)
{
    net_status_t st;
    net_get_status(&st);
    return s_started && st.state != NET_CONNECTING; // connected, or WiFi off / not set up
}

/** Drive the buzzer pin low: a floating pin may sound (NovelLife SE, DEsign). */
static void quiet_buzzer(const board_profile_t *board)
{
    if (board->buzzer == BOARD_PIN_NONE) {
        return;
    }
    gpio_config_t io = {.pin_bit_mask = 1ULL << board->buzzer, .mode = GPIO_MODE_OUTPUT};
    gpio_set_level(board->buzzer, 0);
    gpio_config(&io);
}

static void init_nvs(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        // NVS layout from an incompatible version: start fresh (settings are re-entered)
        ESP_LOGW(TAG, "NVS: %s - erasing", esp_err_to_name(err));
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

/** After an NTP sync the RTC gets the exact time, so it is right after the next power cycle. */
static void on_ntp_sync(time_t utc)
{
    esp_err_t err = hwclock_set(utc);
    if (err != ESP_OK && err != ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGW(TAG, "RTC update failed: %s", esp_err_to_name(err));
    }
}

static void log_local_time(void)
{
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    char buf[40];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S %Z", &t);
    ESP_LOGI(TAG, "local time %s (source %s)", buf, tk_source_name(tk_source()));
}

/** Every recognised gesture is logged (to tune the timings) and passed to the clock mode. */
static void on_input(const input_event_t *ev, void *arg)
{
    char text[32];
    ESP_LOGI(TAG, "button: %s", input_event_str(ev, text, sizeof(text)));
    ui_input(ev);
}

/** Verify and fully decode the embedded fallback faces; logs timing as a first benchmark. */
typedef struct {
    const char *name;
    bool found;
} face_lookup_t;

static void match_face(const char *name, void *ctx)
{
    face_lookup_t *l = ctx;
    l->found = l->found || strcmp(name, l->name) == 0;
}

/** True if `name` is a face of the faceview list (REST and MQTT refuse other clock.face values). */
static bool face_known(const char *name)
{
    face_lookup_t l = {.name = name};
    faceview_list(match_face, &l);
    return l.found;
}

static void check_builtin_faces(void)
{
    for (size_t i = 0; i < faces_fallback_count(); i++) {
        const faces_builtin_t *f = faces_fallback_at(i);
        faces_check_stats_t st;
        int64_t t0 = esp_timer_get_time();
        esp_err_t err = faces_check(f, &st);
        int64_t us = esp_timer_get_time() - t0;
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "fallback face %ux%u: %s", f->width, f->height, esp_err_to_name(err));
            continue;
        }
        ESP_LOGI(TAG,
                 "fallback face %ux%u: %u bytes, %u glyphs OK, %lld us (%lld us/glyph), "
                 "work buffer %u bytes",
                 f->width, f->height, (unsigned)f->size, st.glyphs, us,
                 us / (st.glyphs ? st.glyphs : 1), (unsigned)st.max_work_size);
    }
}

void app_main(void)
{
    logbuf_init(); // before the first line to keep (P5.10)
    const esp_app_desc_t *app = esp_app_get_description();
    esp_chip_info_t chip;
    esp_chip_info(&chip);

    ESP_LOGI(TAG, "EleksTubeHAX2 %s (IDF %s), chip model %d rev %d, %d core(s)", app->version,
             app->idf_ver, chip.model, chip.revision, chip.cores);

    bool safe = safemode_init();         // first: decides from the reset reason (P5.3)
    esp_err_t wd_err = watchdog_start(); // restarts a clock that hangs (P5.12)
    if (wd_err != ESP_OK) {
        ESP_LOGW(TAG, "watchdog: %s", esp_err_to_name(wd_err));
    }
    init_nvs();
    esp_err_t cfg_err = cfg_init_nvs();
    if (cfg_err != ESP_OK) {
        ESP_LOGE(TAG, "settings: %s - running with defaults", esp_err_to_name(cfg_err));
    }
    tk_init();
    // safe mode: no board peripherals (a bad profile or face may have caused the crashes)
    const board_profile_t *board = safe ? NULL : board_get_active();
    bool healthy = false; // display, clock and REST API started (confirms a new firmware)

    size_t dump_addr, dump_size;
    if (esp_core_dump_image_get(&dump_addr, &dump_size) == ESP_OK) {
        ESP_LOGW(TAG,
                 "crash report of an earlier run stored (%u bytes): console 'coredump', "
                 "GET /api/system/coredump",
                 (unsigned)dump_size);
    }
    check_builtin_faces();
    esp_err_t st_err = storage_mount();
    if (st_err != ESP_OK) {
        ESP_LOGW(TAG, "storage: %s - only the embedded face is available", esp_err_to_name(st_err));
    }
    if (!safe) {
        tk_set_sync_hook(on_ntp_sync);
    }
    if (board) {
        ESP_LOGI(TAG, "board %s (%s)", board->id, board->name);
        quiet_buzzer(board);
    } else {
        ESP_LOGW(TAG, "no board profile selected: console 'board set <id>' or the web UI");
    }
    if (board && hwclock_init(board) == ESP_OK) {
        hwclock_restore_system_time();
    }
    log_local_time();
    if (board) {
        esp_err_t bl_err = backlight_start(board);
        if (bl_err != ESP_OK && bl_err != ESP_ERR_NOT_SUPPORTED) {
            ESP_LOGW(TAG, "backlight: %s", esp_err_to_name(bl_err));
        }
        esp_err_t in_err = input_start(board, NULL, on_input, NULL);
        if (in_err != ESP_OK) {
            ESP_LOGW(TAG, "buttons: %s", esp_err_to_name(in_err));
        }
        esp_err_t err = display_init(board);
        if (err == ESP_OK) {
            err = faceview_init(display_width(), display_height(), STORAGE_FACES);
        }
        if (err == ESP_OK) {
            api_set_face_check(face_known);
            err = ui_start();
        }
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "display / clock start failed: %s", esp_err_to_name(err));
        }
        healthy = err == ESP_OK;
    }
    net_force_ap(safe); // the setup network stays reachable in safe mode
    esp_err_t net_err = net_start();
    if (net_err != ESP_OK) {
        ESP_LOGW(TAG, "network: %s", esp_err_to_name(net_err));
        healthy = false;
    } else {
        esp_err_t api_err = api_start();
        if (api_err != ESP_OK) {
            ESP_LOGW(TAG, "REST API: %s", esp_err_to_name(api_err));
        }
        healthy = healthy && api_err == ESP_OK;
        esp_err_t log_err = logbuf_start(); // syslog, if set
        if (log_err != ESP_OK) {
            ESP_LOGW(TAG, "syslog: %s", esp_err_to_name(log_err));
        }
    }
    if (!safe && net_err == ESP_OK) {
        esp_err_t mq_err = mqtt_ha_start(faceview_list, ui_is_night); // Home Assistant (Phase 6)
        if (mq_err != ESP_OK) {
            ESP_LOGW(TAG, "MQTT: %s", esp_err_to_name(mq_err));
        }
    }
    update_init(!safe); // daily release check if upd.mode asks for it (P5.2)
    // a new firmware is kept once display, clock, REST API and WiFi run (P5.1); otherwise it
    // returns to the previous firmware
    s_started = healthy;
    ota_confirm_when(firmware_healthy, OTA_CONFIRM_MS, OTA_ROLLBACK_MS);
    esp_err_t cli_err = cli_start();
    if (cli_err != ESP_OK) {
        ESP_LOGW(TAG, "console: %s", esp_err_to_name(cli_err));
    }
    ESP_LOGI(TAG, "free heap %u bytes, largest block %u bytes",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    size_t psram = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    if (psram) {
        ESP_LOGI(TAG, "PSRAM %u bytes, %u free", (unsigned)psram,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    }
}
