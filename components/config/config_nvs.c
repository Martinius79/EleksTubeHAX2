// SPDX-License-Identifier: GPL-3.0-or-later
// NVS settings backend (namespace "cfg").

#include "config.h"
#include "nvs.h"

static nvs_handle_t s_nvs;

static esp_err_t map(esp_err_t err)
{
    return err == ESP_ERR_NVS_NOT_FOUND ? ESP_ERR_NOT_FOUND : err;
}

static esp_err_t get_int(void *ctx, const char *key, int32_t *out)
{
    return map(nvs_get_i32(s_nvs, key, out));
}

static esp_err_t set_int(void *ctx, const char *key, int32_t value)
{
    return nvs_set_i32(s_nvs, key, value);
}

static esp_err_t get_str(void *ctx, const char *key, char *out, size_t out_size)
{
    size_t len = out_size;
    return map(nvs_get_str(s_nvs, key, out, &len));
}

static esp_err_t set_str(void *ctx, const char *key, const char *value)
{
    return nvs_set_str(s_nvs, key, value);
}

static esp_err_t erase(void *ctx, const char *key)
{
    return map(nvs_erase_key(s_nvs, key));
}

static esp_err_t commit(void *ctx)
{
    return nvs_commit(s_nvs);
}

esp_err_t cfg_init_nvs(void)
{
    if (!s_nvs) {
        esp_err_t err = nvs_open("cfg", NVS_READWRITE, &s_nvs);
        if (err != ESP_OK) {
            return err;
        }
    }
    cfg_backend_t backend = {get_int, set_int, get_str, set_str, erase, commit, NULL};
    return cfg_init(&backend, NULL, 0, CFG_SCHEMA_VERSION);
}
