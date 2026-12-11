// SPDX-License-Identifier: GPL-3.0-or-later
// Register layout of the I2C RTC chips (pure logic, host-tested), see hwclock.h.

#include "hwclock.h"

static bool bcd_ok(uint8_t v)
{
    return (v & 0x0F) <= 9 && (v >> 4) <= 9;
}

static int from_bcd(uint8_t v)
{
    return (v >> 4) * 10 + (v & 0x0F);
}

static uint8_t to_bcd(int v)
{
    return (uint8_t)(((v / 10) << 4) | (v % 10));
}

/** Common part: seconds, minutes, hours (24 h, or 12 h with bit 5 = PM), date, month, year. */
static esp_err_t decode(uint8_t sec, uint8_t min, uint8_t hour_reg, uint8_t date, uint8_t month,
                        uint8_t year, struct tm *utc)
{
    int hour;
    if (hour_reg & 0x40) { // 12-hour mode (DS3231 / DS1307; written by other firmware)
        uint8_t h12 = hour_reg & 0x1F;
        if (!bcd_ok(h12)) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        hour = from_bcd(h12) % 12 + ((hour_reg & 0x20) ? 12 : 0);
    } else {
        if (!bcd_ok(hour_reg & 0x3F)) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        hour = from_bcd(hour_reg & 0x3F);
    }
    if (!bcd_ok(sec) || !bcd_ok(min) || !bcd_ok(date) || !bcd_ok(month) || !bcd_ok(year)) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    struct tm t = {
        .tm_sec = from_bcd(sec),
        .tm_min = from_bcd(min),
        .tm_hour = hour,
        .tm_mday = from_bcd(date),
        .tm_mon = from_bcd(month) - 1,
        .tm_year = from_bcd(year) + 100,
    };
    if (t.tm_sec > 59 || t.tm_min > 59 || t.tm_hour > 23 || t.tm_mday < 1 || t.tm_mday > 31 ||
        t.tm_mon < 0 || t.tm_mon > 11) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    *utc = t;
    return ESP_OK;
}

esp_err_t rtc_i2c_decode(board_rtc_type_t type, const uint8_t regs[RTC_I2C_TIME_REGS],
                         uint8_t status, struct tm *utc)
{
    if (!regs || !utc) {
        return ESP_ERR_INVALID_ARG;
    }
    switch (type) {
        case BOARD_RTC_DS3231:
            if (status & 0x80) { // OSF: the oscillator stopped (never set / battery lost)
                return ESP_ERR_INVALID_STATE;
            }
            // regs: sec, min, hour, day 1..7, date, month (bit 7: century), year
            return decode(regs[0] & 0x7F, regs[1] & 0x7F, regs[2] & 0x7F, regs[4] & 0x3F,
                          regs[5] & 0x1F, regs[6], utc);
        case BOARD_RTC_DS1307:
            if (regs[0] & 0x80) { // CH: clock halted (new chip, or stopped by other firmware)
                return ESP_ERR_INVALID_STATE;
            }
            // regs: sec, min, hour, day 1..7, date, month, year (no century bit); no status
            return decode(regs[0] & 0x7F, regs[1] & 0x7F, regs[2] & 0x7F, regs[4] & 0x3F,
                          regs[5] & 0x1F, regs[6], utc);
        case BOARD_RTC_RX8025T:
            if (status & 0x02) { // VLF: voltage low, data lost
                return ESP_ERR_INVALID_STATE;
            }
            // regs: sec, min, hour (24 h only), weekday bit mask, date, month, year
            return decode(regs[0] & 0x7F, regs[1] & 0x7F, regs[2] & 0x3F, regs[4] & 0x3F,
                          regs[5] & 0x1F, regs[6], utc);
        default:
            return ESP_ERR_NOT_SUPPORTED;
    }
}

esp_err_t rtc_i2c_encode(board_rtc_type_t type, const struct tm *utc,
                         uint8_t regs[RTC_I2C_TIME_REGS])
{
    if (!utc || !regs || utc->tm_year < 100 || utc->tm_year > 199) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t day;
    switch (type) {
        case BOARD_RTC_DS3231:
        case BOARD_RTC_DS1307:
            day = to_bcd(utc->tm_wday ? utc->tm_wday : 7); // 1..7, Sunday = 7
            break;
        case BOARD_RTC_RX8025T:
            day = (uint8_t)(1u << (utc->tm_wday % 7)); // one bit per weekday, Sunday = bit 0
            break;
        default:
            return ESP_ERR_NOT_SUPPORTED;
    }
    regs[0] = to_bcd(utc->tm_sec); // DS1307: CH = 0 starts the oscillator
    regs[1] = to_bcd(utc->tm_min);
    regs[2] = to_bcd(utc->tm_hour); // 24-hour mode
    regs[3] = day;
    regs[4] = to_bcd(utc->tm_mday);
    regs[5] = to_bcd(utc->tm_mon + 1); // DS3231 century bit 0: 2000..2099
    regs[6] = to_bcd(utc->tm_year - 100);
    return ESP_OK;
}
