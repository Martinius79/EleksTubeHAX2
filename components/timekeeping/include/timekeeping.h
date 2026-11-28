// SPDX-License-Identifier: GPL-3.0-or-later
// Time zones (IANA name -> POSIX TZ, D-013), time source state and SNTP.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// --- time zones ------------------------------------------------------------------------------

/** POSIX TZ string for an IANA name (e.g. "Europe/Berlin"), or NULL if unknown. */
const char *tz_posix(const char *iana);

/** Apply a time zone to localtime() via setenv("TZ")/tzset(). ESP_ERR_NOT_FOUND if unknown. */
esp_err_t tz_apply(const char *iana);

/** Known zones, sorted by name (for pickers in console / web UI). */
size_t tz_count(void);
const char *tz_name_at(size_t index);

/** Version of the embedded tz database, e.g. "2026f". */
const char *tz_version(void);

/** Apply the "time.tz" setting now and whenever it changes (needs cfg_init()). Unknown zones
 * fall back to UTC. */
esp_err_t tk_init(void);

// --- time source -----------------------------------------------------------------------------

typedef enum {
    TK_SOURCE_NONE,   // clock never set since boot
    TK_SOURCE_RTC,    // read from the battery-backed RTC
    TK_SOURCE_NTP,    // synchronised via SNTP
    TK_SOURCE_MANUAL, // set by the user
} tk_source_t;

/** Record where the current system time came from (called by RTC driver / SNTP / UI). */
void tk_set_source(tk_source_t source, time_t when);

tk_source_t tk_source(void);
const char *tk_source_name(tk_source_t source);

/** Time of the last successful setting from `tk_source()` (0 if never). */
time_t tk_last_set(void);

/** Plausibility check: a system time before 2025 means "never set". */
bool tk_time_plausible(time_t t);

/** Called after every successful SNTP sync (e.g. to write the time to the RTC). */
void tk_set_sync_hook(void (*hook)(time_t utc));

/** Start SNTP with the given server (chips only; needs a running network interface). */
esp_err_t tk_sntp_start(const char *server);

#ifdef __cplusplus
}
#endif
