// SPDX-License-Identifier: GPL-3.0-or-later
// In-memory settings backend (host tests, tooling).

#include <string.h>

#include "config.h"

static int find(cfg_mem_store_t *st, const char *key)
{
    for (size_t i = 0; i < st->count; i++) {
        if (strcmp(st->entries[i].key, key) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static int find_or_add(cfg_mem_store_t *st, const char *key)
{
    int i = find(st, key);
    if (i >= 0) {
        return i;
    }
    if (st->count >= sizeof(st->entries) / sizeof(st->entries[0]) || strlen(key) > CFG_KEY_MAX) {
        return -1;
    }
    i = (int)st->count++;
    memset(&st->entries[i], 0, sizeof(st->entries[i]));
    strcpy(st->entries[i].key, key);
    return i;
}

static esp_err_t get_int(void *ctx, const char *key, int32_t *out)
{
    int i = find(ctx, key);
    cfg_mem_store_t *st = ctx;
    if (i < 0 || st->entries[i].is_str) {
        return ESP_ERR_NOT_FOUND;
    }
    *out = st->entries[i].i;
    return ESP_OK;
}

static esp_err_t set_int(void *ctx, const char *key, int32_t value)
{
    cfg_mem_store_t *st = ctx;
    int i = find_or_add(st, key);
    if (i < 0) {
        return ESP_ERR_NO_MEM;
    }
    st->entries[i].is_str = false;
    st->entries[i].i = value;
    return ESP_OK;
}

static esp_err_t get_str(void *ctx, const char *key, char *out, size_t out_size)
{
    cfg_mem_store_t *st = ctx;
    int i = find(st, key);
    if (i < 0 || !st->entries[i].is_str) {
        return ESP_ERR_NOT_FOUND;
    }
    if (strlen(st->entries[i].s) >= out_size) {
        return ESP_ERR_INVALID_SIZE;
    }
    strcpy(out, st->entries[i].s);
    return ESP_OK;
}

static esp_err_t set_str(void *ctx, const char *key, const char *value)
{
    cfg_mem_store_t *st = ctx;
    if (strlen(value) >= CFG_STR_MAX) {
        return ESP_ERR_INVALID_SIZE;
    }
    int i = find_or_add(st, key);
    if (i < 0) {
        return ESP_ERR_NO_MEM;
    }
    st->entries[i].is_str = true;
    strcpy(st->entries[i].s, value);
    return ESP_OK;
}

static esp_err_t erase(void *ctx, const char *key)
{
    cfg_mem_store_t *st = ctx;
    int i = find(st, key);
    if (i < 0) {
        return ESP_ERR_NOT_FOUND;
    }
    st->entries[i] = st->entries[--st->count];
    return ESP_OK;
}

static esp_err_t commit(void *ctx)
{
    ((cfg_mem_store_t *)ctx)->commits++;
    return ESP_OK;
}

void cfg_backend_mem(cfg_backend_t *backend, cfg_mem_store_t *store)
{
    *backend = (cfg_backend_t){get_int, set_int, get_str, set_str, erase, commit, store};
}
