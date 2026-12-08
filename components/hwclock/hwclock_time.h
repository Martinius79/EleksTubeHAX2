// SPDX-License-Identifier: GPL-3.0-or-later
// UTC conversion helper (see hwclock_time.c).

#pragma once

#include <time.h>

/** Seconds since the epoch for a broken-down UTC time (inverse of gmtime_r). */
time_t hwclock_tm_to_epoch(const struct tm *utc);
