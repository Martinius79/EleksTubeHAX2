// SPDX-License-Identifier: GPL-3.0-or-later
// Settings cache, validation, schema migration, change listeners and delayed writes.

#include <stdlib.h>
#include <string.h>

#include "config_internal.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sdkconfig.h"

#if !CONFIG_IDF_TARGET_LINUX
#include "esp_timer.h"
#endif

#define MAX_LISTENERS 8

typedef struct {
    int32_t i;
    char s[CFG_STR_MAX];
    bool dirty;
} value_t;

static struct {
    bool ready;
    cfg_backend_t backend;
    SemaphoreHandle_t lock;
    value_t *values;
    bool dirty;
    struct {
        cfg_listener_t fn;
        void *arg;
    } listeners[MAX_LISTENERS];
#if !CONFIG_IDF_TARGET_LINUX
    esp_timer_handle_t timer;
#endif
} s;

size_t cfg_item_count(void)
{
    return cfg_item_total;
}

const cfg_item_t *cfg_item_at(size_t index)
{
    return index < cfg_item_total ? &cfg_items[index] : NULL;
}

static int find_index(const char *key)
{
    if (!key) {
        return -1;
    }
    for (size_t i = 0; i < cfg_item_total; i++) {
        if (strcmp(cfg_items[i].key, key) == 0) {
            return (int)i;
        }
    }
    return -1;
}

const cfg_item_t *cfg_find(const char *key)
{
    int i = find_index(key);
    return i < 0 ? NULL : &cfg_items[i];
}

static bool int_valid(const cfg_item_t *it, int32_t v)
{
    return v >= it->min && v <= it->max;
}

static bool str_valid(const cfg_item_t *it, const char *v)
{
    return v && strlen(v) <= it->max_len && it->max_len < CFG_STR_MAX;
}

static void set_default(size_t i)
{
    const cfg_item_t *it = &cfg_items[i];
    value_t *v = &s.values[i];
    if (it->type == CFG_TYPE_STR) {
        strncpy(v->s, it->def_str ? it->def_str : "", sizeof(v->s) - 1);
        v->s[sizeof(v->s) - 1] = '\0';
    } else {
        v->i = it->def;
    }
}

static void load_item(size_t i)
{
    const cfg_item_t *it = &cfg_items[i];
    value_t *v = &s.values[i];
    set_default(i);
    if (it->type == CFG_TYPE_STR) {
        char buf[CFG_STR_MAX];
        if (s.backend.get_str(s.backend.ctx, it->key, buf, sizeof(buf)) == ESP_OK &&
            str_valid(it, buf)) {
            strcpy(v->s, buf);
        }
    } else {
        int32_t x;
        if (s.backend.get_int(s.backend.ctx, it->key, &x) == ESP_OK && int_valid(it, x)) {
            v->i = x;
        }
    }
}

static esp_err_t migrate(const cfg_migration_t *migrations, size_t count, uint32_t target)
{
    int32_t stored = 0;
    esp_err_t err = s.backend.get_int(s.backend.ctx, CFG_SCHEMA_KEY, &stored);
    if (err != ESP_OK && err != ESP_ERR_NOT_FOUND) {
        return err;
    }
    if (stored > (int32_t)target) {
        return ESP_OK; // written by a newer firmware: read what we understand, change nothing
    }
    for (int32_t v = stored < 0 ? 0 : stored; v < (int32_t)target; v++) {
        if ((size_t)v >= count || !migrations[v]) {
            return ESP_ERR_NOT_SUPPORTED;
        }
        err = migrations[v](&s.backend);
        if (err != ESP_OK) {
            return err;
        }
    }
    if (err == ESP_ERR_NOT_FOUND || stored != (int32_t)target) {
        err = s.backend.set_int(s.backend.ctx, CFG_SCHEMA_KEY, (int32_t)target);
        if (err == ESP_OK) {
            err = s.backend.commit(s.backend.ctx);
        }
        return err;
    }
    return ESP_OK;
}

#if !CONFIG_IDF_TARGET_LINUX
static void on_write_timer(void *arg)
{
    (void)arg;
    cfg_flush();
}
#endif

esp_err_t cfg_init(const cfg_backend_t *backend, const cfg_migration_t *migrations,
                   size_t migration_count, uint32_t schema_version)
{
    if (!backend || !backend->get_int || !backend->set_int || !backend->get_str ||
        !backend->set_str || !backend->erase || !backend->commit) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s.ready) {
        return ESP_ERR_INVALID_STATE;
    }
    s.backend = *backend;
    if (!migrations) {
        migrations = cfg_builtin_migrations;
        migration_count = CFG_SCHEMA_VERSION;
        schema_version = CFG_SCHEMA_VERSION;
    }
    esp_err_t err = migrate(migrations, migration_count, schema_version);
    if (err != ESP_OK) {
        return err;
    }
    s.values = calloc(cfg_item_total, sizeof(value_t));
    s.lock = xSemaphoreCreateMutex();
    if (!s.values || !s.lock) {
        cfg_deinit();
        return ESP_ERR_NO_MEM;
    }
    for (size_t i = 0; i < cfg_item_total; i++) {
        load_item(i);
    }
#if !CONFIG_IDF_TARGET_LINUX
    const esp_timer_create_args_t targs = {.callback = on_write_timer, .name = "cfg_write"};
    err = esp_timer_create(&targs, &s.timer);
    if (err != ESP_OK) {
        cfg_deinit();
        return err;
    }
#endif
    s.dirty = false;
    s.ready = true;
    return ESP_OK;
}

void cfg_deinit(void)
{
#if !CONFIG_IDF_TARGET_LINUX
    if (s.timer) {
        esp_timer_stop(s.timer);
        esp_timer_delete(s.timer);
    }
#endif
    if (s.lock) {
        vSemaphoreDelete(s.lock);
    }
    free(s.values);
    memset(&s, 0, sizeof(s));
}

static void notify(const char *key)
{
    for (int i = 0; i < MAX_LISTENERS; i++) {
        if (s.listeners[i].fn) {
            s.listeners[i].fn(key, s.listeners[i].arg);
        }
    }
}

static void schedule_write(void)
{
#if !CONFIG_IDF_TARGET_LINUX
    esp_timer_stop(s.timer); // restart: write CFG_WRITE_DELAY_MS after the last change
    esp_timer_start_once(s.timer, (uint64_t)CFG_WRITE_DELAY_MS * 1000);
#endif
}

/** Lookup with type check; returns the index or a negative esp_err_t. */
static int lookup(const char *key, cfg_type_t want_a, cfg_type_t want_b, esp_err_t *err)
{
    if (!s.ready) {
        *err = ESP_ERR_INVALID_STATE;
        return -1;
    }
    int i = find_index(key);
    if (i < 0) {
        *err = ESP_ERR_NOT_FOUND;
        return -1;
    }
    if (cfg_items[i].type != want_a && cfg_items[i].type != want_b) {
        *err = ESP_ERR_INVALID_ARG;
        return -1;
    }
    *err = ESP_OK;
    return i;
}

esp_err_t cfg_get_int(const char *key, int32_t *out)
{
    esp_err_t err;
    int i = lookup(key, CFG_TYPE_INT, CFG_TYPE_BOOL, &err);
    if (i < 0 || !out) {
        return out ? err : ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(s.lock, portMAX_DELAY);
    *out = s.values[i].i;
    xSemaphoreGive(s.lock);
    return ESP_OK;
}

esp_err_t cfg_get_bool(const char *key, bool *out)
{
    int32_t v;
    esp_err_t err = cfg_get_int(key, &v);
    if (err == ESP_OK && out) {
        *out = v != 0;
    }
    return out ? err : ESP_ERR_INVALID_ARG;
}

esp_err_t cfg_get_str(const char *key, char *out, size_t out_size)
{
    esp_err_t err;
    int i = lookup(key, CFG_TYPE_STR, CFG_TYPE_STR, &err);
    if (i < 0 || !out || out_size == 0) {
        return (out && out_size) ? err : ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(s.lock, portMAX_DELAY);
    size_t len = strlen(s.values[i].s);
    if (len >= out_size) {
        err = ESP_ERR_INVALID_SIZE;
    } else {
        memcpy(out, s.values[i].s, len + 1);
    }
    xSemaphoreGive(s.lock);
    return err;
}

static esp_err_t set_int_type(const char *key, int32_t value, cfg_type_t type)
{
    esp_err_t err;
    int i = lookup(key, type, type, &err);
    if (i < 0) {
        return err;
    }
    if (!int_valid(&cfg_items[i], value)) {
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(s.lock, portMAX_DELAY);
    bool changed = s.values[i].i != value;
    if (changed) {
        s.values[i].i = value;
        s.values[i].dirty = true;
        s.dirty = true;
    }
    xSemaphoreGive(s.lock);
    if (changed) {
        schedule_write();
        notify(cfg_items[i].key);
    }
    return ESP_OK;
}

esp_err_t cfg_set_int(const char *key, int32_t value)
{
    return set_int_type(key, value, CFG_TYPE_INT);
}

esp_err_t cfg_set_bool(const char *key, bool value)
{
    return set_int_type(key, value ? 1 : 0, CFG_TYPE_BOOL);
}

esp_err_t cfg_set_str(const char *key, const char *value)
{
    esp_err_t err;
    int i = lookup(key, CFG_TYPE_STR, CFG_TYPE_STR, &err);
    if (i < 0) {
        return err;
    }
    if (!str_valid(&cfg_items[i], value)) {
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(s.lock, portMAX_DELAY);
    bool changed = strcmp(s.values[i].s, value) != 0;
    if (changed) {
        strcpy(s.values[i].s, value);
        s.values[i].dirty = true;
        s.dirty = true;
    }
    xSemaphoreGive(s.lock);
    if (changed) {
        schedule_write();
        notify(cfg_items[i].key);
    }
    return ESP_OK;
}

esp_err_t cfg_reset(const char *key)
{
    if (!s.ready) {
        return ESP_ERR_INVALID_STATE;
    }
    for (size_t i = 0; i < cfg_item_total; i++) {
        const cfg_item_t *it = &cfg_items[i];
        if (key && strcmp(it->key, key) != 0) {
            continue;
        }
        esp_err_t err = it->type == CFG_TYPE_STR
                            ? cfg_set_str(it->key, it->def_str ? it->def_str : "")
                        : it->type == CFG_TYPE_BOOL ? cfg_set_bool(it->key, it->def != 0)
                                                    : cfg_set_int(it->key, it->def);
        if (err != ESP_OK) {
            return err;
        }
        if (key) {
            return ESP_OK;
        }
    }
    return key ? ESP_ERR_NOT_FOUND : ESP_OK;
}

esp_err_t cfg_flush(void)
{
    if (!s.ready) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s.lock, portMAX_DELAY);
    esp_err_t err = ESP_OK;
    bool wrote = false;
    for (size_t i = 0; err == ESP_OK && i < cfg_item_total; i++) {
        value_t *v = &s.values[i];
        if (!v->dirty) {
            continue;
        }
        const cfg_item_t *it = &cfg_items[i];
        err = it->type == CFG_TYPE_STR ? s.backend.set_str(s.backend.ctx, it->key, v->s)
                                       : s.backend.set_int(s.backend.ctx, it->key, v->i);
        if (err == ESP_OK) {
            v->dirty = false;
            wrote = true;
        }
    }
    if (err == ESP_OK && wrote) {
        err = s.backend.commit(s.backend.ctx);
    }
    if (err == ESP_OK) {
        s.dirty = false;
    }
    xSemaphoreGive(s.lock);
    return err;
}

bool cfg_dirty(void)
{
    return s.ready && s.dirty;
}

esp_err_t cfg_subscribe(cfg_listener_t listener, void *arg)
{
    if (!listener) {
        return ESP_ERR_INVALID_ARG;
    }
    for (int i = 0; i < MAX_LISTENERS; i++) {
        if (!s.listeners[i].fn) {
            s.listeners[i].fn = listener;
            s.listeners[i].arg = arg;
            return ESP_OK;
        }
    }
    return ESP_ERR_NO_MEM;
}
