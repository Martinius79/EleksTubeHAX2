// SPDX-License-Identifier: GPL-3.0-or-later
// Board RTC: DS1302 over GPIO (IPSTube). Other chips follow with their boards (Phase 7).

#include <sys/time.h>

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "hwclock.h"
#include "hwclock_time.h"
#include "timekeeping.h"

static const char *TAG = "hwclock";

static struct {
    board_rtc_type_t type;
    int8_t sclk, io, ce;
    ds1302_bus_t bus;
} s;

static void g_ce(void *ctx, bool level)
{
    gpio_set_level(s.ce, level);
}

static void g_sclk(void *ctx, bool level)
{
    gpio_set_level(s.sclk, level);
}

static void g_io_write(void *ctx, bool level)
{
    gpio_set_direction(s.io, GPIO_MODE_OUTPUT);
    gpio_set_level(s.io, level);
}

static bool g_io_read(void *ctx)
{
    gpio_set_direction(s.io, GPIO_MODE_INPUT);
    return gpio_get_level(s.io);
}

static void g_delay(void *ctx, uint32_t us)
{
    esp_rom_delay_us(us);
}

esp_err_t hwclock_init(const board_profile_t *board)
{
    ESP_RETURN_ON_FALSE(board, ESP_ERR_INVALID_ARG, TAG, "board");
    s.type = board->rtc.type;
    if (s.type != BOARD_RTC_DS1302) {
        return ESP_ERR_NOT_SUPPORTED; // none, or an I2C RTC not implemented yet
    }
    s.sclk = board->rtc.pin_a;
    s.io = board->rtc.pin_b;
    s.ce = board->rtc.pin_c;
    gpio_config_t out = {.pin_bit_mask = (1ULL << s.sclk) | (1ULL << s.ce) | (1ULL << s.io),
                         .mode = GPIO_MODE_OUTPUT};
    ESP_RETURN_ON_ERROR(gpio_config(&out), TAG, "gpio");
    gpio_set_level(s.ce, 0);
    gpio_set_level(s.sclk, 0);
    s.bus = (ds1302_bus_t){g_ce, g_sclk, g_io_write, g_io_read, g_delay, NULL};
    return ESP_OK;
}

esp_err_t hwclock_get(time_t *utc)
{
    ESP_RETURN_ON_FALSE(s.type == BOARD_RTC_DS1302, ESP_ERR_NOT_SUPPORTED, TAG, "no RTC");
    struct tm t;
    esp_err_t err = ds1302_read(&s.bus, &t);
    if (err == ESP_OK) {
        *utc = hwclock_tm_to_epoch(&t);
    }
    return err;
}

esp_err_t hwclock_set(time_t utc)
{
    ESP_RETURN_ON_FALSE(s.type == BOARD_RTC_DS1302, ESP_ERR_NOT_SUPPORTED, TAG, "no RTC");
    struct tm t;
    gmtime_r(&utc, &t);
    return ds1302_write(&s.bus, &t);
}

esp_err_t hwclock_restore_system_time(void)
{
    if (tk_time_plausible(time(NULL))) {
        return ESP_ERR_INVALID_STATE; // already set (e.g. after a soft reset)
    }
    time_t utc;
    esp_err_t err = hwclock_get(&utc);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "no valid time in the RTC: %s", esp_err_to_name(err));
        return err;
    }
    if (!tk_time_plausible(utc)) {
        ESP_LOGW(TAG, "RTC time %lld not plausible", (long long)utc);
        return ESP_ERR_INVALID_RESPONSE;
    }
    struct timeval tv = {.tv_sec = utc};
    settimeofday(&tv, NULL);
    tk_set_source(TK_SOURCE_RTC, utc);
    ESP_LOGI(TAG, "system time set from RTC: %lld", (long long)utc);
    return ESP_OK;
}
