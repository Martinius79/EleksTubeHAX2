// SPDX-License-Identifier: GPL-3.0-or-later
// UTC struct tm <-> epoch without timegm() (newlib has none; mktime() would apply the TZ).

#include "hwclock_time.h"

time_t hwclock_tm_to_epoch(const struct tm *t)
{
    // days from civil date (Howard Hinnant's algorithm), valid for the proleptic Gregorian calendar
    int y = t->tm_year + 1900;
    int m = t->tm_mon + 1;
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy =
        (153 * (unsigned)(m + (m > 2 ? -3 : 9)) + 2) / 5 + (unsigned)t->tm_mday - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const long days = (long)era * 146097 + (long)doe - 719468;
    return (time_t)days * 86400 + t->tm_hour * 3600 + t->tm_min * 60 + t->tm_sec;
}
