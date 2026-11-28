// SPDX-License-Identifier: GPL-3.0-or-later
// Battery-backed real-time clocks. The RTC keeps UTC (never local time - no DST trouble).
//
// DS1302 (IPSTube): 3-wire serial, implemented over a small bus interface so the protocol can be
// tested on the host against a simulated chip. DS3231 / RX8025T (I2C) follow in Phase 7.

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "board.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// --- DS1302 protocol -------------------------------------------------------------------------

/** Pin-level access for the DS1302 3-wire bus (CE, SCLK, bidirectional IO). */
typedef struct {
    void (*ce)(void *ctx, bool level);
    void (*sclk)(void *ctx, bool level);
    void (*io_write)(void *ctx, bool level); // also switches IO to output
    bool (*io_read)(void *ctx);              // also switches IO to input
    void (*delay_us)(void *ctx, uint32_t us);
    void *ctx;
} ds1302_bus_t;

/**
 * Read date and time (UTC) with one clock burst. ESP_ERR_INVALID_STATE if the oscillator is
 * halted (clock never set / battery lost), ESP_ERR_INVALID_RESPONSE for implausible data
 * (e.g. no chip: all bits 0 or 1).
 */
esp_err_t ds1302_read(const ds1302_bus_t *bus, struct tm *utc);

/** Write date and time (UTC, years 2000-2099), start the oscillator, 24-hour mode. */
esp_err_t ds1302_write(const ds1302_bus_t *bus, const struct tm *utc);

// --- board RTC -------------------------------------------------------------------------------

/** Set up the RTC of the board (no-op ESP_ERR_NOT_SUPPORTED for boards without RTC). */
esp_err_t hwclock_init(const board_profile_t *board);

/** Read the RTC as UTC epoch seconds. */
esp_err_t hwclock_get(time_t *utc);

/** Write UTC epoch seconds to the RTC. */
esp_err_t hwclock_set(time_t utc);

/**
 * Boot helper: if the system clock is not plausible yet, set it from the RTC (time source RTC).
 * Returns ESP_OK if the system time was set.
 */
esp_err_t hwclock_restore_system_time(void);

#ifdef __cplusplus
}
#endif
