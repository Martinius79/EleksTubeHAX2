// SPDX-License-Identifier: GPL-3.0-or-later
// DS1302 trickle-charge timekeeping chip, 3-wire protocol (datasheet: Maxim DS1302).
//
// Command byte, sent LSB first: bit 7 = 1, bit 6 = RAM(1)/clock(0), bits 5..1 = address,
// bit 0 = read(1)/write(0). Data bits are clocked in on rising SCLK edges; when reading, the chip
// drives IO after each falling edge (the first bit after the last command bit's falling edge).

#include "hwclock.h"

#define CMD_CLOCK_BURST_WRITE 0xBE
#define CMD_CLOCK_BURST_READ  0xBF
#define CMD_WP_WRITE          0x8E // write-protect register
#define T_US                  2    // >= 1 us at 2 V; generous for 3.3 V

#define SEC_CH  0x80 // clock halt
#define HOUR_12 0x80 // 12-hour mode flag

static void write_byte(const ds1302_bus_t *b, uint8_t v)
{
    for (int i = 0; i < 8; i++) {
        b->io_write(b->ctx, (v >> i) & 1);
        b->delay_us(b->ctx, T_US);
        b->sclk(b->ctx, true);
        b->delay_us(b->ctx, T_US);
        b->sclk(b->ctx, false);
    }
}

static uint8_t read_byte(const ds1302_bus_t *b)
{
    uint8_t v = 0;
    for (int i = 0; i < 8; i++) {
        b->delay_us(b->ctx, T_US);
        if (b->io_read(b->ctx)) {
            v |= (uint8_t)(1u << i);
        }
        b->sclk(b->ctx, true);
        b->delay_us(b->ctx, T_US);
        b->sclk(b->ctx, false);
    }
    return v;
}

static void begin(const ds1302_bus_t *b)
{
    b->sclk(b->ctx, false);
    b->ce(b->ctx, true);
    b->delay_us(b->ctx, 4);
}

static void end(const ds1302_bus_t *b)
{
    b->ce(b->ctx, false);
    b->delay_us(b->ctx, 4);
}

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

esp_err_t ds1302_read(const ds1302_bus_t *bus, struct tm *utc)
{
    if (!bus || !utc) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t r[8];
    begin(bus);
    write_byte(bus, CMD_CLOCK_BURST_READ);
    for (int i = 0; i < 8; i++) {
        r[i] = read_byte(bus);
    }
    end(bus);

    if (r[0] & SEC_CH) {
        return ESP_ERR_INVALID_STATE; // oscillator halted: time not kept
    }
    uint8_t sec = r[0] & 0x7F, min = r[1] & 0x7F, date = r[3] & 0x3F, month = r[4] & 0x1F,
            year = r[6];
    int hour;
    if (r[2] & HOUR_12) { // 12-hour mode (written by other firmware): bit 5 = PM
        uint8_t h12 = r[2] & 0x1F;
        if (!bcd_ok(h12)) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        hour = from_bcd(h12) % 12 + ((r[2] & 0x20) ? 12 : 0);
    } else {
        if (!bcd_ok(r[2] & 0x3F)) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        hour = from_bcd(r[2] & 0x3F);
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

esp_err_t ds1302_write(const ds1302_bus_t *bus, const struct tm *utc)
{
    if (!bus || !utc || utc->tm_year < 100 || utc->tm_year > 199) {
        return ESP_ERR_INVALID_ARG;
    }
    begin(bus);
    write_byte(bus, CMD_WP_WRITE);
    write_byte(bus, 0x00); // clear write protect
    end(bus);

    uint8_t r[8] = {
        to_bcd(utc->tm_sec) & 0x7F, // CH = 0: oscillator runs
        to_bcd(utc->tm_min),
        to_bcd(utc->tm_hour), // 24-hour mode
        to_bcd(utc->tm_mday),
        to_bcd(utc->tm_mon + 1),
        to_bcd(utc->tm_wday ? utc->tm_wday : 7), // 1..7, Sunday = 7
        to_bcd(utc->tm_year - 100),
        0x80, // write protect on again
    };
    begin(bus);
    write_byte(bus, CMD_CLOCK_BURST_WRITE);
    for (int i = 0; i < 8; i++) {
        write_byte(bus, r[i]);
    }
    end(bus);
    return ESP_OK;
}
