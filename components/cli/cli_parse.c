// SPDX-License-Identifier: GPL-3.0-or-later
// Console argument parsing (pure functions).

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "cli.h"

esp_err_t cli_parse_bool(const char *s, bool *out)
{
    static const char *const yes[] = {"1", "true", "on", "yes"};
    static const char *const no[] = {"0", "false", "off", "no"};
    if (!s || !out) {
        return ESP_ERR_INVALID_ARG;
    }
    for (int i = 0; i < 4; i++) {
        if (strcasecmp(s, yes[i]) == 0) {
            *out = true;
            return ESP_OK;
        }
        if (strcasecmp(s, no[i]) == 0) {
            *out = false;
            return ESP_OK;
        }
    }
    return ESP_ERR_INVALID_ARG;
}

esp_err_t cli_parse_int(const char *s, int32_t *out)
{
    if (!s || !out || !*s || isspace((unsigned char)*s)) {
        return ESP_ERR_INVALID_ARG;
    }
    char *end = NULL;
    errno = 0;
    long long v = strtoll(s, &end, 0); // base 0: decimal, 0x hex, leading 0 octal
    if (errno || !end || *end || v < INT32_MIN || v > INT32_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    // reject octal surprises like "010" == 8: only plain decimal or 0x hex
    const char *p = (*s == '-' || *s == '+') ? s + 1 : s;
    if (p[0] == '0' && p[1] && p[1] != 'x' && p[1] != 'X') {
        return ESP_ERR_INVALID_ARG;
    }
    *out = (int32_t)v;
    return ESP_OK;
}

static bool days_ok(int y, int m, int d)
{
    static const int dim[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    int max = dim[m - 1] + (m == 2 && leap ? 1 : 0);
    return d >= 1 && d <= max;
}

esp_err_t cli_parse_datetime(const char *s, struct tm *out)
{
    if (!s || !out) {
        return ESP_ERR_INVALID_ARG;
    }
    int y, mo, d, h, mi, sec = 0, n = 0;
    char sep;
    int got = sscanf(s, "%4d-%2d-%2d%c%2d:%2d:%2d%n", &y, &mo, &d, &sep, &h, &mi, &sec, &n);
    if (got != 7) {
        sec = 0;
        n = 0;
        got = sscanf(s, "%4d-%2d-%2d%c%2d:%2d%n", &y, &mo, &d, &sep, &h, &mi, &n);
        if (got != 6) {
            return ESP_ERR_INVALID_ARG;
        }
    }
    if (s[n] != '\0' || (sep != ' ' && sep != 'T') || y < 2000 || y > 2099 || mo < 1 || mo > 12 ||
        !days_ok(y, mo, d) || h > 23 || mi > 59 || sec > 59 || h < 0 || mi < 0 || sec < 0) {
        return ESP_ERR_INVALID_ARG;
    }
    *out = (struct tm){.tm_year = y - 1900,
                       .tm_mon = mo - 1,
                       .tm_mday = d,
                       .tm_hour = h,
                       .tm_min = mi,
                       .tm_sec = sec,
                       .tm_isdst = -1};
    return ESP_OK;
}

static int hex_digit(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                  : -1;
}

esp_err_t cli_parse_hex(const char *s, uint8_t *out, size_t max, size_t *len)
{
    size_t n = 0;
    for (; s[0]; s += 2) {
        int hi = hex_digit(s[0]);
        int lo = hi < 0 ? -1 : hex_digit(s[1]);
        if (lo < 0 || n == max) {
            return ESP_ERR_INVALID_ARG;
        }
        out[n++] = (uint8_t)(hi << 4 | lo);
    }
    *len = n;
    return n ? ESP_OK : ESP_ERR_INVALID_ARG;
}
