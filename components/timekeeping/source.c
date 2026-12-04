// SPDX-License-Identifier: GPL-3.0-or-later
// Time source bookkeeping.

#include "timekeeping.h"

#define PLAUSIBLE_AFTER 1735689600 // 2025-01-01T00:00:00Z

static tk_source_t s_source = TK_SOURCE_NONE;
static time_t s_last_set;

void tk_set_source(tk_source_t source, time_t when)
{
    s_source = source;
    s_last_set = when;
}

tk_source_t tk_source(void)
{
    return s_source;
}

const char *tk_source_name(tk_source_t source)
{
    switch (source) {
        case TK_SOURCE_NONE:
            return "none";
        case TK_SOURCE_RTC:
            return "rtc";
        case TK_SOURCE_NTP:
            return "ntp";
        case TK_SOURCE_MANUAL:
            return "manual";
    }
    return "?";
}

time_t tk_last_set(void)
{
    return s_last_set;
}

bool tk_time_plausible(time_t t)
{
    return t >= PLAUSIBLE_AFTER;
}
