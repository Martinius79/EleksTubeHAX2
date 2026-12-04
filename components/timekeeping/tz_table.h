// SPDX-License-Identifier: GPL-3.0-or-later
// Generated time zone table (tz_table.c, see tools/tz/gen_tz_table.py).

#pragma once

#include <stddef.h>

typedef struct {
    const char *name;  // IANA name, table sorted in strcmp order
    const char *posix; // POSIX TZ string for setenv("TZ")
} tz_entry_t;

extern const tz_entry_t tz_table[];
extern const size_t tz_table_len;
extern const char tz_data_version[];
