// SPDX-License-Identifier: GPL-3.0-or-later
// File names of clock faces: <name>_<width>x<height>.etf

#include <stdio.h>
#include <string.h>

#include "faces.h"

static bool valid_name(const char *name)
{
    size_t len = strlen(name);
    if (len == 0 || len > FACES_NAME_MAX) {
        return false;
    }
    // no dots, slashes or upper case: safe in a path and on case-insensitive file systems
    return strspn(name, "abcdefghijklmnopqrstuvwxyz0123456789-_") == len;
}

esp_err_t faces_file_name(const char *name, uint16_t width, uint16_t height, char *out, size_t size)
{
    if (!name || !valid_name(name)) {
        return ESP_ERR_INVALID_ARG;
    }
    int n = snprintf(out, size, "%s_%ux%u.etf", name, width, height);
    return n > 0 && (size_t)n < size ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

bool faces_parse_file_name(const char *file, uint16_t width, uint16_t height,
                           char name[FACES_NAME_MAX + 1])
{
    char suffix[24];
    int slen = snprintf(suffix, sizeof(suffix), "_%ux%u.etf", width, height);
    size_t len = strlen(file);
    if (len <= (size_t)slen || len - slen > FACES_NAME_MAX ||
        strcmp(file + len - slen, suffix) != 0) {
        return false;
    }
    memcpy(name, file, len - slen);
    name[len - slen] = '\0';
    return valid_name(name);
}
