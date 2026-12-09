// SPDX-License-Identifier: GPL-3.0-or-later
// Settings as JSON and the password check of the REST API (pure, host-tested), see api.h.

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "api.h"
#include "cJSON.h"
#include "config.h"
#include "timekeeping.h"

static const char *type_name(cfg_type_t type)
{
    switch (type) {
        case CFG_TYPE_BOOL:
            return "bool";
        case CFG_TYPE_INT:
            return "int";
        default:
            return "str";
    }
}

/** The current value of `it` as a JSON value (NULL if it cannot be read). */
static cJSON *value_json(const cfg_item_t *it)
{
    if (it->type == CFG_TYPE_STR) {
        char s[CFG_STR_MAX];
        return cfg_get_str(it->key, s, sizeof(s)) == ESP_OK ? cJSON_CreateString(s) : NULL;
    }
    int32_t v;
    if (cfg_get_int(it->key, &v) != ESP_OK) {
        return NULL;
    }
    return it->type == CFG_TYPE_BOOL ? cJSON_CreateBool(v) : cJSON_CreateNumber(v);
}

static bool is_set(const cfg_item_t *it)
{
    char s[CFG_STR_MAX] = "";
    return it->type == CFG_TYPE_STR ? cfg_get_str(it->key, s, sizeof(s)) == ESP_OK && s[0] : true;
}

static cJSON *schema_entry(const cfg_item_t *it)
{
    cJSON *e = cJSON_CreateObject();
    if (!e) {
        return NULL;
    }
    cJSON_AddStringToObject(e, "key", it->key);
    cJSON_AddStringToObject(e, "type", type_name(it->type));
    if (it->secret) {
        cJSON_AddBoolToObject(e, "secret", true);
        cJSON_AddBoolToObject(e, "set", is_set(it));
    } else {
        cJSON *v = value_json(it);
        if (v) {
            cJSON_AddItemToObject(e, "value", v);
        }
    }
    switch (it->type) {
        case CFG_TYPE_BOOL:
            cJSON_AddBoolToObject(e, "default", it->def);
            break;
        case CFG_TYPE_INT:
            cJSON_AddNumberToObject(e, "default", it->def);
            cJSON_AddNumberToObject(e, "min", it->min);
            cJSON_AddNumberToObject(e, "max", it->max);
            break;
        case CFG_TYPE_STR:
            if (!it->secret) {
                cJSON_AddStringToObject(e, "default", it->def_str ? it->def_str : "");
            }
            cJSON_AddNumberToObject(e, "max_len", it->max_len);
            break;
    }
    cJSON_AddStringToObject(e, "help", it->help ? it->help : "");
    return e;
}

char *api_config_json(bool schema)
{
    cJSON *root = schema ? cJSON_CreateArray() : cJSON_CreateObject();
    if (!root) {
        return NULL;
    }
    for (size_t i = 0; i < cfg_item_count(); i++) {
        const cfg_item_t *it = cfg_item_at(i);
        if (schema) {
            cJSON *e = schema_entry(it);
            if (e) {
                cJSON_AddItemToArray(root, e);
            }
        } else if (!it->secret) {
            cJSON *v = value_json(it);
            if (v) {
                cJSON_AddItemToObject(root, it->key, v);
            }
        }
    }
    char *out = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return out;
}

static esp_err_t fail(esp_err_t err, char *msg, size_t size, const char *fmt, ...)
{
    if (msg && size) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(msg, size, fmt, ap);
        va_end(ap);
    }
    return err;
}

static bool (*s_face_known)(const char *name);

void api_set_face_check(bool (*known)(const char *name))
{
    s_face_known = known;
}

/** Check one value against its item; ESP_OK or an error with a message. */
static esp_err_t check(const cfg_item_t *it, const cJSON *v, char *msg, size_t size)
{
    if (cJSON_IsNull(v)) {
        return ESP_OK; // reset to the default
    }
    switch (it->type) {
        case CFG_TYPE_BOOL:
            if (!cJSON_IsBool(v)) {
                return fail(ESP_ERR_INVALID_ARG, msg, size, "%s: expected true or false", it->key);
            }
            return ESP_OK;
        case CFG_TYPE_INT: {
            double d = cJSON_IsNumber(v) ? v->valuedouble : NAN;
            if (!(d >= it->min && d <= it->max) || d != floor(d)) {
                return fail(ESP_ERR_INVALID_ARG, msg, size, "%s: expected an integer %ld..%ld",
                            it->key, (long)it->min, (long)it->max);
            }
            return ESP_OK;
        }
        case CFG_TYPE_STR:
            if (!cJSON_IsString(v) || strlen(v->valuestring) > it->max_len) {
                return fail(ESP_ERR_INVALID_ARG, msg, size,
                            "%s: expected a string of at most %u characters", it->key,
                            (unsigned)it->max_len);
            }
            if (strcmp(it->key, "time.tz") == 0 && !tz_posix(v->valuestring)) {
                return fail(ESP_ERR_INVALID_ARG, msg, size, "%s: unknown time zone", it->key);
            }
            if (strcmp(it->key, "clock.face") == 0 && s_face_known &&
                !s_face_known(v->valuestring)) {
                return fail(ESP_ERR_INVALID_ARG, msg, size, "%s: unknown clock face", it->key);
            }
            return ESP_OK;
    }
    return ESP_ERR_INVALID_ARG;
}

static esp_err_t apply(const cfg_item_t *it, const cJSON *v)
{
    if (cJSON_IsNull(v)) {
        return cfg_reset(it->key);
    }
    switch (it->type) {
        case CFG_TYPE_BOOL:
            return cfg_set_bool(it->key, cJSON_IsTrue(v));
        case CFG_TYPE_INT:
            return cfg_set_int(it->key, (int32_t)v->valuedouble);
        default:
            return cfg_set_str(it->key, v->valuestring);
    }
}

esp_err_t api_config_patch(const char *json, size_t len, char *msg, size_t msg_size)
{
    if (msg && msg_size) {
        msg[0] = '\0';
    }
    cJSON *root = json ? cJSON_ParseWithLength(json, len) : NULL;
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return fail(ESP_ERR_INVALID_ARG, msg, msg_size, "expected a JSON object");
    }
    esp_err_t err = ESP_OK;
    const cJSON *v;
    cJSON_ArrayForEach(v, root)
    {
        const cfg_item_t *it = cfg_find(v->string);
        err = it ? check(it, v, msg, msg_size)
                 : fail(ESP_ERR_NOT_FOUND, msg, msg_size, "%s: unknown setting", v->string);
        if (err != ESP_OK) {
            break;
        }
    }
    cJSON_ArrayForEach(v, root)
    {
        if (err != ESP_OK) {
            break;
        }
        const cfg_item_t *it = cfg_find(v->string);
        err = apply(it, v);
        if (err != ESP_OK) {
            fail(err, msg, msg_size, "%s: could not be set", it->key);
        }
    }
    cJSON_Delete(root);
    return err;
}

int api_base64_decode(const char *in, unsigned char *out, size_t out_size)
{
    size_t n = 0;
    unsigned acc = 0;
    int bits = 0;
    for (const char *p = in; *p && *p != '='; p++) {
        char c = *p;
        int v = c >= 'A' && c <= 'Z'   ? c - 'A'
                : c >= 'a' && c <= 'z' ? c - 'a' + 26
                : c >= '0' && c <= '9' ? c - '0' + 52
                : c == '+'             ? 62
                : c == '/'             ? 63
                                       : -1;
        if (v < 0) {
            return -1;
        }
        acc = (acc << 6) | (unsigned)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (n >= out_size) {
                return -1;
            }
            out[n++] = (unsigned char)(acc >> bits);
        }
    }
    return bits >= 6 ? -1 : (int)n; // a single dangling character is not valid base64
}

bool api_auth_ok(const char *authorization, const char *password)
{
    if (!password || !password[0]) {
        return true;
    }
    if (!authorization || strncmp(authorization, "Basic ", 6) != 0) {
        return false;
    }
    unsigned char raw[2 * CFG_STR_MAX + 2];
    int n = api_base64_decode(authorization + 6, raw, sizeof(raw) - 1);
    if (n < 0) {
        return false;
    }
    raw[n] = '\0';
    const unsigned char *colon = memchr(raw, ':', (size_t)n);
    if (!colon) {
        return false;
    }
    const char *given = (const char *)colon + 1;
    size_t want = strlen(password), got = strlen(given);
    unsigned diff = want != got;
    for (size_t i = 0; i < want; i++) {
        diff |= (unsigned char)password[i] ^ (unsigned char)(i < got ? given[i] : 0);
    }
    return diff == 0;
}
