// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the DS1302 driver against a bit-level simulation of the chip.

#include <string.h>
#include <time.h>

#include "hwclock.h"
#include "hwclock_time.h"
#include "test_groups.h"
#include "unity.h"

// --- simulated DS1302 ------------------------------------------------------------------------

typedef struct {
    uint8_t regs[8]; // sec, min, hour, date, month, day, year, write-protect
    bool ce, sclk, host_io, chip_io, chip_drives;
    uint8_t cmd;
    int bit, byte;
    bool cmd_done, reading;
    uint8_t shift;
    int float_level; // level read when nobody drives IO (absent chip): 0 or 1
    bool absent;
    int bad_commands;
} sim_t;

static void sim_ce(void *ctx, bool level)
{
    sim_t *s = ctx;
    if (level && !s->ce) { // CE rising: new transfer
        s->cmd = 0;
        s->bit = s->byte = 0;
        s->cmd_done = s->reading = s->chip_drives = false;
        s->shift = 0;
    }
    if (!level) {
        s->chip_drives = false;
    }
    s->ce = level;
}

static void store(sim_t *s, int index, uint8_t value)
{
    bool wp = s->regs[7] & 0x80;
    if (index == 7 || !wp) {
        s->regs[index] = value;
    }
}

static void sim_sclk(void *ctx, bool level)
{
    sim_t *s = ctx;
    bool rising = level && !s->sclk, falling = !level && s->sclk;
    s->sclk = level;
    if (!s->ce || s->absent) {
        return;
    }
    if (rising) {
        if (!s->cmd_done) {
            s->cmd |= (uint8_t)(s->host_io << s->bit);
            if (++s->bit == 8) {
                s->cmd_done = true;
                s->bit = 0;
                s->reading = s->cmd & 1;
                if (!(s->cmd & 0x80) || (s->cmd & 0x40)) {
                    s->bad_commands++; // not a clock command
                }
            }
        } else if (!s->reading) {
            s->shift |= (uint8_t)(s->host_io << s->bit);
            if (++s->bit == 8) {
                int addr = (s->cmd >> 1) & 0x1F;
                store(s, addr == 31 ? s->byte : (addr == 7 ? 7 : addr), s->shift);
                s->byte++;
                s->bit = 0;
                s->shift = 0;
            }
        }
    } else if (falling && s->cmd_done && s->reading) {
        int addr = (s->cmd >> 1) & 0x1F;
        int index = addr == 31 ? s->byte : addr;
        s->chip_io = index < 8 ? (s->regs[index] >> s->bit) & 1 : 0;
        s->chip_drives = true;
        if (++s->bit == 8) {
            s->bit = 0;
            s->byte++;
        }
    }
}

static void sim_io_write(void *ctx, bool level)
{
    sim_t *s = ctx;
    s->host_io = level;
}

static bool sim_io_read(void *ctx)
{
    sim_t *s = ctx;
    return s->chip_drives ? s->chip_io : s->float_level;
}

static void sim_delay(void *ctx, uint32_t us) {}

static ds1302_bus_t sim_bus(sim_t *s)
{
    return (ds1302_bus_t){sim_ce, sim_sclk, sim_io_write, sim_io_read, sim_delay, s};
}

// --- tests -----------------------------------------------------------------------------------

static void test_write_then_read_round_trip(void)
{
    sim_t sim = {.regs = {0x80, 0, 0, 1, 1, 1, 0, 0x80}}; // halted, write protected
    ds1302_bus_t bus = sim_bus(&sim);
    struct tm in = {.tm_year = 126,
                    .tm_mon = 10,
                    .tm_mday = 28,
                    .tm_hour = 14,
                    .tm_min = 5,
                    .tm_sec = 9,
                    .tm_wday = 6};
    TEST_ASSERT_EQUAL(ESP_OK, ds1302_write(&bus, &in));
    TEST_ASSERT_EQUAL(0, sim.bad_commands);
    const uint8_t expect[8] = {0x09, 0x05, 0x14, 0x28, 0x11, 0x06, 0x26, 0x80};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expect, sim.regs, 8); // BCD, CH cleared, 24 h, WP set again
    struct tm out;
    TEST_ASSERT_EQUAL(ESP_OK, ds1302_read(&bus, &out));
    TEST_ASSERT_EQUAL(126, out.tm_year);
    TEST_ASSERT_EQUAL(10, out.tm_mon);
    TEST_ASSERT_EQUAL(28, out.tm_mday);
    TEST_ASSERT_EQUAL(14, out.tm_hour);
    TEST_ASSERT_EQUAL(5, out.tm_min);
    TEST_ASSERT_EQUAL(9, out.tm_sec);
}

static void test_halted_clock_and_missing_chip(void)
{
    sim_t halted = {.regs = {0x80 | 0x30, 0x15, 0x10, 0x01, 0x01, 0x01, 0x26, 0x80}};
    ds1302_bus_t bus = sim_bus(&halted);
    struct tm t;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, ds1302_read(&bus, &t)); // never set / battery lost

    sim_t high = {.absent = true, .float_level = 1}; // no chip, pull-up: 0xFF everywhere
    bus = sim_bus(&high);
    TEST_ASSERT_NOT_EQUAL(ESP_OK, ds1302_read(&bus, &t));
    sim_t low = {.absent = true, .float_level = 0}; // no chip, pull-down: all zero
    bus = sim_bus(&low);
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_RESPONSE, ds1302_read(&bus, &t)); // date 00 is invalid
}

static void test_reads_12_hour_mode_of_other_firmware(void)
{
    sim_t sim = {.regs = {0x00, 0x30, 0x80 | 0x20 | 0x02, 0x15, 0x06, 0x01, 0x26, 0x80}};
    ds1302_bus_t bus = sim_bus(&sim);
    struct tm t;
    TEST_ASSERT_EQUAL(ESP_OK, ds1302_read(&bus, &t));
    TEST_ASSERT_EQUAL(14, t.tm_hour); // 2 PM
    sim.regs[2] = 0x80 | 0x12;        // 12 AM = midnight
    TEST_ASSERT_EQUAL(ESP_OK, ds1302_read(&bus, &t));
    TEST_ASSERT_EQUAL(0, t.tm_hour);
    sim.regs[2] = 0x80 | 0x20 | 0x12; // 12 PM = noon
    TEST_ASSERT_EQUAL(ESP_OK, ds1302_read(&bus, &t));
    TEST_ASSERT_EQUAL(12, t.tm_hour);
}

static void test_rejects_years_outside_the_chip_range(void)
{
    sim_t sim = {0};
    ds1302_bus_t bus = sim_bus(&sim);
    struct tm t = {.tm_year = 99, .tm_mday = 1};
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, ds1302_write(&bus, &t)); // 1999
    t.tm_year = 200;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, ds1302_write(&bus, &t)); // 2100
}

static void test_utc_epoch_conversion(void)
{
    struct tm t = {.tm_year = 126, .tm_mon = 6, .tm_mday = 1, .tm_hour = 12};
    TEST_ASSERT_EQUAL(1782907200, hwclock_tm_to_epoch(&t));
    struct tm y2k = {.tm_year = 100, .tm_mon = 0, .tm_mday = 1};
    TEST_ASSERT_EQUAL(946684800, hwclock_tm_to_epoch(&y2k));
    // inverse of gmtime_r over the whole DS1302 range, in steps that hit leap days
    for (time_t e = 946684800; e < 4102444800; e += 86400 * 37 + 3613) {
        struct tm g;
        gmtime_r(&e, &g);
        TEST_ASSERT_EQUAL((long long)e, (long long)hwclock_tm_to_epoch(&g));
    }
}

// --- I2C RTCs ---------------------------------------------------------------------------------

static void test_i2c_rtc_round_trip(void)
{
    const board_rtc_type_t types[] = {BOARD_RTC_DS3231, BOARD_RTC_RX8025T, BOARD_RTC_DS1307};
    struct tm in = {.tm_year = 126,
                    .tm_mon = 11,
                    .tm_mday = 11,
                    .tm_hour = 23,
                    .tm_min = 59,
                    .tm_sec = 58,
                    .tm_wday = 5};
    for (size_t i = 0; i < sizeof(types) / sizeof(types[0]); i++) {
        uint8_t r[RTC_I2C_TIME_REGS];
        TEST_ASSERT_EQUAL(ESP_OK, rtc_i2c_encode(types[i], &in, r));
        TEST_ASSERT_EQUAL_HEX8(0x58, r[0]);
        TEST_ASSERT_EQUAL_HEX8(0x23, r[2]);
        TEST_ASSERT_EQUAL_HEX8(0x26, r[6]);
        struct tm out;
        TEST_ASSERT_EQUAL(ESP_OK, rtc_i2c_decode(types[i], r, 0x00, &out));
        TEST_ASSERT_EQUAL(in.tm_year, out.tm_year);
        TEST_ASSERT_EQUAL(in.tm_mon, out.tm_mon);
        TEST_ASSERT_EQUAL(in.tm_mday, out.tm_mday);
        TEST_ASSERT_EQUAL(in.tm_hour, out.tm_hour);
        TEST_ASSERT_EQUAL(in.tm_min, out.tm_min);
        TEST_ASSERT_EQUAL(in.tm_sec, out.tm_sec);
    }
    uint8_t r[RTC_I2C_TIME_REGS];
    rtc_i2c_encode(BOARD_RTC_DS3231, &in, r);
    TEST_ASSERT_EQUAL_HEX8(0x05, r[3]); // Friday = 5
    rtc_i2c_encode(BOARD_RTC_RX8025T, &in, r);
    TEST_ASSERT_EQUAL_HEX8(0x20, r[3]); // weekday bit 5
    rtc_i2c_encode(BOARD_RTC_DS1307, &in, r);
    TEST_ASSERT_EQUAL_HEX8(0x05, r[3]); // Friday = 5, as the DS3231
    in.tm_wday = 0;
    rtc_i2c_encode(BOARD_RTC_DS3231, &in, r);
    TEST_ASSERT_EQUAL_HEX8(0x07, r[3]); // Sunday = 7
    in.tm_year = 99;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, rtc_i2c_encode(BOARD_RTC_DS3231, &in, r));
}

static void test_i2c_rtc_flags_and_garbage(void)
{
    const uint8_t ok[RTC_I2C_TIME_REGS] = {0x30, 0x15, 0x10, 0x04, 0x11, 0x12, 0x26};
    struct tm t;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, rtc_i2c_decode(BOARD_RTC_DS3231, ok, 0x80, &t));
    TEST_ASSERT_EQUAL(ESP_OK, rtc_i2c_decode(BOARD_RTC_DS3231, ok, 0x08, &t)); // EN32kHz only
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, rtc_i2c_decode(BOARD_RTC_RX8025T, ok, 0x02, &t));
    TEST_ASSERT_EQUAL(ESP_OK, rtc_i2c_decode(BOARD_RTC_RX8025T, ok, 0x01, &t)); // VDET only
    // DS1307 / XL1307: CH (seconds bit 7) = oscillator halted, e.g. a new chip at 2000-01-01
    const uint8_t halted[RTC_I2C_TIME_REGS] = {0x80, 0x00, 0x00, 0x01, 0x01, 0x01, 0x00};
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, rtc_i2c_decode(BOARD_RTC_DS1307, halted, 0, &t));
    TEST_ASSERT_EQUAL(ESP_OK, rtc_i2c_decode(BOARD_RTC_DS1307, ok, 0, &t));
    TEST_ASSERT_EQUAL(30, t.tm_sec);
    const uint8_t ff[RTC_I2C_TIME_REGS] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_RESPONSE, rtc_i2c_decode(BOARD_RTC_DS3231, ff, 0, &t));
    // DS3231 in 12-hour mode: 0x40 | PM (0x20) | 11 -> 23 h
    uint8_t pm[RTC_I2C_TIME_REGS] = {0x00, 0x00, 0x71, 0x01, 0x01, 0x01, 0x26};
    TEST_ASSERT_EQUAL(ESP_OK, rtc_i2c_decode(BOARD_RTC_DS3231, pm, 0, &t));
    TEST_ASSERT_EQUAL(23, t.tm_hour);
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_SUPPORTED, rtc_i2c_decode(BOARD_RTC_DS1302, ok, 0, &t));
}

void run_rtc_tests(void)
{
    RUN_TEST(test_i2c_rtc_round_trip);
    RUN_TEST(test_i2c_rtc_flags_and_garbage);
    RUN_TEST(test_write_then_read_round_trip);
    RUN_TEST(test_halted_clock_and_missing_chip);
    RUN_TEST(test_reads_12_hour_mode_of_other_firmware);
    RUN_TEST(test_rejects_years_outside_the_chip_range);
    RUN_TEST(test_utc_epoch_conversion);
}
