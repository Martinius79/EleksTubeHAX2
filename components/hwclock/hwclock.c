// SPDX-License-Identifier: GPL-3.0-or-later
// Board RTC: DS1302 over GPIO (IPSTube), DS3231, RX8025T or DS1307 on I2C.

#include <sys/time.h>

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "hwclock.h"
#include "hwclock_time.h"
#include "i2cbus.h"
#include "timekeeping.h"

static const char *TAG = "hwclock";

#define DS3231_ADDR     0x68 // DS1307 too
#define DS3231_CONTROL  0x0E // bit 7 EOSC: oscillator off on battery
#define DS3231_STATUS   0x0F // bit 7 OSF: oscillator stopped
#define RX8025T_ADDR    0x32
#define RX8025T_EXT     0x0D
#define RX8025T_STATUS  0x0E // bit 1 VLF: data lost, bit 0 VDET
#define RX8025T_CONTROL 0x0F
#define RX8025T_CSEL_2S 0x40 // temperature compensation every 2 s (as v1)
#define RTC_I2C_HZ      100000

static struct {
    board_rtc_type_t type;
    int8_t sclk, io, ce;
    ds1302_bus_t bus;
    i2c_master_dev_handle_t dev;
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
    board_rtc_type_t type = board->rtc.type;
    if (type == BOARD_RTC_DS3231 || type == BOARD_RTC_RX8025T || type == BOARD_RTC_DS1307) {
        uint8_t addr = type == BOARD_RTC_RX8025T ? RX8025T_ADDR : DS3231_ADDR;
        // pin_a = SCL, pin_b = SDA
        ESP_RETURN_ON_ERROR(
            i2cbus_add_device(board->rtc.pin_b, board->rtc.pin_a, addr, RTC_I2C_HZ, &s.dev), TAG,
            "RTC at 0x%02x", addr);
        s.type = board->rtc.type;
        ESP_LOGI(TAG, "%s found",
                 type == BOARD_RTC_DS3231    ? "DS3231"
                 : type == BOARD_RTC_RX8025T ? "RX8025T"
                                             : "DS1307");
        return ESP_OK;
    }
    if (board->rtc.type != BOARD_RTC_DS1302) {
        return ESP_ERR_NOT_SUPPORTED; // no RTC chip
    }
    s.type = board->rtc.type;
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

static bool is_i2c(void)
{
    return s.dev != NULL; // only set for the I2C chips
}

static esp_err_t i2c_read(struct tm *t)
{
    uint8_t regs[RTC_I2C_TIME_REGS], status = 0;
    ESP_RETURN_ON_ERROR(i2cbus_read_reg(s.dev, 0x00, regs, sizeof(regs)), TAG, "read");
    if (s.type != BOARD_RTC_DS1307) { // the DS1307 has no status register (CH bit in regs[0])
        ESP_RETURN_ON_ERROR(
            i2cbus_read_reg(s.dev, s.type == BOARD_RTC_DS3231 ? DS3231_STATUS : RX8025T_STATUS,
                            &status, 1),
            TAG, "status");
    }
    return rtc_i2c_decode(s.type, regs, status, t);
}

static esp_err_t i2c_write(const struct tm *t)
{
    uint8_t regs[RTC_I2C_TIME_REGS];
    ESP_RETURN_ON_ERROR(rtc_i2c_encode(s.type, t, regs), TAG, "encode");
    if (s.type == BOARD_RTC_RX8025T) {
        uint8_t ext = 0x00, status = 0x00, control = RX8025T_CSEL_2S;
        ESP_RETURN_ON_ERROR(i2cbus_write_reg(s.dev, RX8025T_EXT, &ext, 1), TAG, "ext");
        ESP_RETURN_ON_ERROR(i2cbus_write_reg(s.dev, 0x00, regs, sizeof(regs)), TAG, "time");
        ESP_RETURN_ON_ERROR(i2cbus_write_reg(s.dev, RX8025T_STATUS, &status, 1), TAG, "status");
        return i2cbus_write_reg(s.dev, RX8025T_CONTROL, &control, 1);
    }
    ESP_RETURN_ON_ERROR(i2cbus_write_reg(s.dev, 0x00, regs, sizeof(regs)), TAG, "time");
    if (s.type == BOARD_RTC_DS1307) {
        return ESP_OK; // CH cleared with the seconds register
    }
    uint8_t v;
    ESP_RETURN_ON_ERROR(i2cbus_read_reg(s.dev, DS3231_CONTROL, &v, 1), TAG, "control");
    v &= (uint8_t)~0x80; // keep the oscillator running on battery
    ESP_RETURN_ON_ERROR(i2cbus_write_reg(s.dev, DS3231_CONTROL, &v, 1), TAG, "control");
    ESP_RETURN_ON_ERROR(i2cbus_read_reg(s.dev, DS3231_STATUS, &v, 1), TAG, "status");
    v &= (uint8_t)~0x80; // clear OSF: the time is valid now
    return i2cbus_write_reg(s.dev, DS3231_STATUS, &v, 1);
}

esp_err_t hwclock_get(time_t *utc)
{
    if (s.type != BOARD_RTC_DS1302 && !is_i2c()) {
        return ESP_ERR_NOT_SUPPORTED; // board without RTC chip: not an error
    }
    struct tm t;
    esp_err_t err = is_i2c() ? i2c_read(&t) : ds1302_read(&s.bus, &t);
    if (err == ESP_OK) {
        *utc = hwclock_tm_to_epoch(&t);
    }
    return err;
}

esp_err_t hwclock_set(time_t utc)
{
    if (s.type != BOARD_RTC_DS1302 && !is_i2c()) {
        return ESP_ERR_NOT_SUPPORTED; // board without RTC chip: not an error
    }
    struct tm t;
    gmtime_r(&utc, &t);
    return is_i2c() ? i2c_write(&t) : ds1302_write(&s.bus, &t);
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
