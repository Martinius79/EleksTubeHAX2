// SPDX-License-Identifier: GPL-3.0-or-later
// Runtime settings (D-007): typed items with defaults and limits, stored in NVS with a schema
// version, change notifications and delayed writes (flash wear, like v1 markDirty).
//
// Items are declared once in config_items.c. Access by key:
//   int32_t b;  cfg_get_int("disp.bright", &b);
//   cfg_set_int("disp.bright", 128);        // validated, cached, written after a delay
//   char tz[48]; cfg_get_str("time.tz", tz, sizeof(tz));
//
// Keys follow NVS rules (max 15 characters).

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CFG_KEY_MAX        15
#define CFG_STR_MAX        64 // longest string value incl. NUL
#define CFG_SCHEMA_KEY     "_schema"
#define CFG_WRITE_DELAY_MS 3000

typedef enum {
    CFG_TYPE_BOOL,
    CFG_TYPE_INT, // int32 with min/max
    CFG_TYPE_STR,
} cfg_type_t;

typedef struct {
    const char *key;
    cfg_type_t type;
    int32_t def; // BOOL / INT default
    int32_t min, max;
    const char *def_str; // STR default
    uint8_t max_len;     // STR: max length without NUL (< CFG_STR_MAX)
    const char *help;
    bool secret; // never shown (passwords): console and REST print only whether it is set
} cfg_item_t;

/** Storage backend (NVS on the chips, memory for host tests). All values are int32 or str. */
typedef struct {
    esp_err_t (*get_int)(void *ctx, const char *key, int32_t *out); // ESP_ERR_NOT_FOUND if unset
    esp_err_t (*set_int)(void *ctx, const char *key, int32_t value);
    esp_err_t (*get_str)(void *ctx, const char *key, char *out, size_t out_size);
    esp_err_t (*set_str)(void *ctx, const char *key, const char *value);
    esp_err_t (*erase)(void *ctx, const char *key);
    esp_err_t (*commit)(void *ctx);
    void *ctx;
} cfg_backend_t;

/** One schema migration step: upgrades the stored data from version n to n + 1. */
typedef esp_err_t (*cfg_migration_t)(const cfg_backend_t *backend);

/** Called after a value changed (from the task that called cfg_set_*). */
typedef void (*cfg_listener_t)(const char *key, void *arg);

/** Current schema version of the stored settings. */
#define CFG_SCHEMA_VERSION 1

/**
 * Load all items from the backend (defaults for missing or invalid values), running schema
 * migrations first. `migrations[i]` upgrades version i to i + 1; pass NULL/0 for the built-in
 * list. Data written by a newer firmware (higher schema) is left untouched and read as is.
 */
esp_err_t cfg_init(const cfg_backend_t *backend, const cfg_migration_t *migrations,
                   size_t migration_count, uint32_t schema_version);

/** cfg_init() with the NVS backend (namespace "cfg") and the built-in migrations. */
esp_err_t cfg_init_nvs(void);

void cfg_deinit(void);

/** Item table access (for console, REST and web UI). */
size_t cfg_item_count(void);
const cfg_item_t *cfg_item_at(size_t index);
const cfg_item_t *cfg_find(const char *key);

esp_err_t cfg_get_int(const char *key, int32_t *out); // also for BOOL (0/1)
esp_err_t cfg_get_bool(const char *key, bool *out);
esp_err_t cfg_get_str(const char *key, char *out, size_t out_size);

/** Set a value. ESP_ERR_INVALID_ARG if out of range / too long, ESP_ERR_NOT_FOUND if no such
 * key, ESP_ERR_INVALID_STATE before cfg_init(). Unchanged values neither notify nor write. */
esp_err_t cfg_set_int(const char *key, int32_t value);
esp_err_t cfg_set_bool(const char *key, bool value);
esp_err_t cfg_set_str(const char *key, const char *value);

/** Reset one item (or all with key == NULL) to its default. */
esp_err_t cfg_reset(const char *key);

/** Write pending changes now (normally done CFG_WRITE_DELAY_MS after the last change). */
esp_err_t cfg_flush(void);

/** True while changes are waiting to be written. */
bool cfg_dirty(void);

/** Register a change listener (up to 8). */
esp_err_t cfg_subscribe(cfg_listener_t listener, void *arg);

/** In-memory backend for tests and tooling. `store` must outlive its use. */
typedef struct {
    struct {
        char key[CFG_KEY_MAX + 1];
        bool is_str;
        int32_t i;
        char s[CFG_STR_MAX];
    } entries[64];
    size_t count;
    unsigned commits; // number of commit() calls (tests check write behaviour)
} cfg_mem_store_t;

void cfg_backend_mem(cfg_backend_t *backend, cfg_mem_store_t *store);

#ifdef __cplusplus
}
#endif
