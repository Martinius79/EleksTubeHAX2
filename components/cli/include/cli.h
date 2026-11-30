// SPDX-License-Identifier: GPL-3.0-or-later
// Serial console (esp_console REPL over UART/USB-CDC): board, settings, time zone, time.
//
//   board [list | set <id>]        config [list | get <key> | set <key> <value> | reset [key]]
//   tz [list [prefix] | set <name>] time [set YYYY-MM-DD HH:MM[:SS]]
//   face [list | set <name> | bench | test]    heap    reboot

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Start the REPL on the default console UART. */
esp_err_t cli_start(void);

// --- argument parsing (pure, host-tested) ----------------------------------------------------

/** "1/0", "true/false", "on/off", "yes/no" (any case). */
esp_err_t cli_parse_bool(const char *s, bool *out);

/** Decimal or 0x-hex, optional sign, whole string must be a number within int32. */
esp_err_t cli_parse_int(const char *s, int32_t *out);

/** "YYYY-MM-DD HH:MM" or "YYYY-MM-DD HH:MM:SS" (also with 'T') -> struct tm (local time). */
esp_err_t cli_parse_datetime(const char *s, struct tm *out);

#ifdef __cplusplus
}
#endif
