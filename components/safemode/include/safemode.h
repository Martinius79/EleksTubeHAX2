// SPDX-License-Identifier: GPL-3.0-or-later
// Safe mode (P5.3): after SAFEMODE_CRASHES crashes in a row, each before the firmware ran
// SAFEMODE_STABLE_MS, the next start leaves displays and other board peripherals off and only
// runs network, setup network, REST API, web UI and console, so a bad board profile or setting
// can be fixed. The counter lives in RTC memory: it survives crash resets, not a power loss.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SAFEMODE_CRASHES   3
#define SAFEMODE_STABLE_MS 60000

// --- pure logic (host-tested) ----------------------------------------------------------------

typedef enum {
    SAFEMODE_RESET_CLEAN, // power-on, restart on request, reset pin, ...
    SAFEMODE_RESET_CRASH, // panic, watchdog, brownout
} safemode_reset_t;

/** Content of the RTC memory (garbage after a power loss, detected by the check word). */
typedef struct {
    uint32_t magic;
    uint32_t crashes; // crash resets in a row before the firmware became stable
    uint32_t forced;  // safe mode requested for the next start
    uint32_t check;
} safemode_rtc_t;

/**
 * Account for a start after a reset of kind `reset`. Returns true if this start runs in safe
 * mode; `crashes` (may be NULL) receives the crash count that led to it. Safe mode clears the
 * counter, so the start after it is a normal one again.
 */
bool safemode_boot(safemode_rtc_t *rtc, safemode_reset_t reset, uint32_t *crashes);

/** The firmware ran long enough: crashes from now on start counting at zero. */
void safemode_stable(safemode_rtc_t *rtc);

/** Request safe mode for the next start. */
void safemode_force(safemode_rtc_t *rtc);

// --- chips -----------------------------------------------------------------------------------

/** Call first in app_main: decides about safe mode for this start (see safemode_boot). */
bool safemode_init(void);

bool safemode_active(void);

/** Crash resets in a row that led to this safe mode start (0 if it was requested). */
uint32_t safemode_crashes(void);

/** The next start runs in safe mode (followed by a restart from the caller). */
void safemode_request(void);

#ifdef __cplusplus
}
#endif
