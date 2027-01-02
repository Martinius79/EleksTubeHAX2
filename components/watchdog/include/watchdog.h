// SPDX-License-Identifier: GPL-3.0-or-later
// Last resort against a clock that hangs (P5.12, D-040): the watchdog in the RTC domain restarts
// the chip when the firmware has not fed it for WATCHDOG_TIMEOUT_MS. The interrupt and task
// watchdogs of ESP-IDF act first and leave a core dump, but they need running code; this one
// resets the chip by itself.

#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WATCHDOG_TIMEOUT_MS 30000
#define WATCHDOG_FEED_MS    5000

/** Start the watchdog and feed it from a timer from now on. */
esp_err_t watchdog_start(void);

/** For tests: stop the other watchdogs and both cores. Only the RTC watchdog ends this. */
void watchdog_test_hang(void);

#ifdef __cplusplus
}
#endif
