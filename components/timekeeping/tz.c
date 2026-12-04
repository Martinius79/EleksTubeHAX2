// SPDX-License-Identifier: GPL-3.0-or-later
// Time zone lookup over the generated table.

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "timekeeping.h"
#include "tz_table.h"

const char *tz_posix(const char *iana)
{
    if (!iana) {
        return NULL;
    }
    size_t lo = 0, hi = tz_table_len;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = strcmp(tz_table[mid].name, iana);
        if (c == 0) {
            return tz_table[mid].posix;
        }
        if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

esp_err_t tz_apply(const char *iana)
{
    const char *posix = tz_posix(iana);
    if (!posix) {
        return ESP_ERR_NOT_FOUND;
    }
    if (setenv("TZ", posix, 1) != 0) {
        return ESP_ERR_NO_MEM;
    }
    tzset();
    return ESP_OK;
}

size_t tz_count(void)
{
    return tz_table_len;
}

const char *tz_name_at(size_t index)
{
    return index < tz_table_len ? tz_table[index].name : NULL;
}

const char *tz_version(void)
{
    return tz_data_version;
}
