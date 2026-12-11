// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for components/config (settings, validation, migration, delayed writes).

#include <string.h>

#include "config.h"
#include "test_groups.h"
#include "unity.h"

static cfg_mem_store_t store;
static cfg_backend_t backend;

static void fresh(void)
{
    cfg_deinit();
    memset(&store, 0, sizeof(store));
    cfg_backend_mem(&backend, &store);
}

static void test_item_table_consistent(void)
{
    for (size_t i = 0; i < cfg_item_count(); i++) {
        const cfg_item_t *it = cfg_item_at(i);
        TEST_ASSERT_LESS_OR_EQUAL_MESSAGE(CFG_KEY_MAX, strlen(it->key), it->key);
        TEST_ASSERT_EQUAL_PTR_MESSAGE(it, cfg_find(it->key), it->key); // unique keys
        if (it->type == CFG_TYPE_STR) {
            TEST_ASSERT_LESS_THAN_MESSAGE(CFG_STR_MAX, it->max_len, it->key);
            TEST_ASSERT_LESS_OR_EQUAL_MESSAGE(it->max_len, strlen(it->def_str ? it->def_str : ""),
                                              it->key);
        } else {
            TEST_ASSERT_TRUE_MESSAGE(it->def >= it->min && it->def <= it->max, it->key);
        }
    }
    TEST_ASSERT_NULL(cfg_item_at(cfg_item_count()));
}

static void test_defaults_and_schema_on_first_start(void)
{
    fresh();
    TEST_ASSERT_EQUAL(ESP_OK, cfg_init(&backend, NULL, 0, 0));
    int32_t v;
    TEST_ASSERT_EQUAL(ESP_OK, cfg_get_int("disp.bright", &v));
    TEST_ASSERT_EQUAL(255, v);
    bool b;
    TEST_ASSERT_EQUAL(ESP_OK, cfg_get_bool("clock.24h", &b));
    TEST_ASSERT_TRUE(b);
    char tz[48];
    TEST_ASSERT_EQUAL(ESP_OK, cfg_get_str("time.tz", tz, sizeof(tz)));
    TEST_ASSERT_EQUAL_STRING("Europe/Berlin", tz);
    // only the schema version was written, nothing else
    TEST_ASSERT_EQUAL(1, store.count);
    TEST_ASSERT_EQUAL_STRING(CFG_SCHEMA_KEY, store.entries[0].key);
    TEST_ASSERT_EQUAL(CFG_SCHEMA_VERSION, store.entries[0].i);
    TEST_ASSERT_FALSE(cfg_dirty());
}

static void test_validation(void)
{
    fresh();
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, cfg_set_int("disp.bright", 1));
    TEST_ASSERT_EQUAL(ESP_OK, cfg_init(&backend, NULL, 0, 0));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cfg_set_int("disp.bright", 256));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cfg_set_int("disp.bright", -1));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cfg_set_int("night.start", 24 * 60));
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, cfg_set_int("no.such.key", 1));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cfg_set_int("clock.24h", 1)); // BOOL needs set_bool
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cfg_set_str("disp.bright", "1"));
    char longname[CFG_STR_MAX];
    memset(longname, 'x', 32);
    longname[32] = '\0'; // dev.name allows 31
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, cfg_set_str("dev.name", longname));
    longname[31] = '\0';
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_str("dev.name", longname));
    char small[4];
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, cfg_get_str("time.tz", small, sizeof(small)));
    TEST_ASSERT_TRUE(cfg_dirty()); // the valid dev.name change is pending
}

static void test_delayed_write_and_reload(void)
{
    fresh();
    TEST_ASSERT_EQUAL(ESP_OK, cfg_init(&backend, NULL, 0, 0));
    unsigned commits = store.commits;
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_int("disp.bright", 77));
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_bool("night.on", false)); // default: on
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_str("clock.face", "nixie-glow"));
    TEST_ASSERT_TRUE(cfg_dirty());
    TEST_ASSERT_EQUAL(commits, store.commits); // nothing written yet
    TEST_ASSERT_EQUAL(ESP_OK, cfg_flush());
    TEST_ASSERT_EQUAL(commits + 1, store.commits); // one commit for all changes
    TEST_ASSERT_FALSE(cfg_dirty());
    TEST_ASSERT_EQUAL(ESP_OK, cfg_flush());
    TEST_ASSERT_EQUAL(commits + 1, store.commits); // nothing pending: no write

    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_int("disp.bright", 77)); // unchanged value
    TEST_ASSERT_FALSE(cfg_dirty());

    cfg_deinit(); // reboot with the same storage
    TEST_ASSERT_EQUAL(ESP_OK, cfg_init(&backend, NULL, 0, 0));
    int32_t v;
    bool b;
    char face[32];
    TEST_ASSERT_EQUAL(ESP_OK, cfg_get_int("disp.bright", &v));
    TEST_ASSERT_EQUAL(77, v);
    TEST_ASSERT_EQUAL(ESP_OK, cfg_get_bool("night.on", &b));
    TEST_ASSERT_FALSE(b);
    TEST_ASSERT_EQUAL(ESP_OK, cfg_get_str("clock.face", face, sizeof(face)));
    TEST_ASSERT_EQUAL_STRING("nixie-glow", face);
}

static void test_invalid_stored_values_fall_back_to_default(void)
{
    fresh();
    backend.set_int(backend.ctx, CFG_SCHEMA_KEY, CFG_SCHEMA_VERSION);
    backend.set_int(backend.ctx, "disp.bright", 9999);   // out of range
    backend.set_str(backend.ctx, "led.mode", "rainbow"); // wrong type
    TEST_ASSERT_EQUAL(ESP_OK, cfg_init(&backend, NULL, 0, 0));
    int32_t v;
    TEST_ASSERT_EQUAL(ESP_OK, cfg_get_int("disp.bright", &v));
    TEST_ASSERT_EQUAL(255, v);
    TEST_ASSERT_EQUAL(ESP_OK, cfg_get_int("led.mode", &v));
    TEST_ASSERT_EQUAL(1, v);
}

// A schema-2 world: version 1 stored brightness under "bright" in percent.
static esp_err_t mig_0_1(const cfg_backend_t *b)
{
    return ESP_OK;
}

static esp_err_t mig_1_2(const cfg_backend_t *b)
{
    int32_t pct;
    if (b->get_int(b->ctx, "bright", &pct) == ESP_OK) {
        esp_err_t err = b->set_int(b->ctx, "disp.bright", pct * 255 / 100);
        if (err == ESP_OK) {
            err = b->erase(b->ctx, "bright");
        }
        return err;
    }
    return ESP_OK;
}

static void test_migration_renames_and_rescales(void)
{
    fresh();
    backend.set_int(backend.ctx, CFG_SCHEMA_KEY, 1);
    backend.set_int(backend.ctx, "bright", 40);
    const cfg_migration_t migs[] = {mig_0_1, mig_1_2};
    TEST_ASSERT_EQUAL(ESP_OK, cfg_init(&backend, migs, 2, 2));
    int32_t v;
    TEST_ASSERT_EQUAL(ESP_OK, cfg_get_int("disp.bright", &v));
    TEST_ASSERT_EQUAL(102, v);
    int32_t schema;
    TEST_ASSERT_EQUAL(ESP_OK, backend.get_int(backend.ctx, CFG_SCHEMA_KEY, &schema));
    TEST_ASSERT_EQUAL(2, schema);
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, backend.get_int(backend.ctx, "bright", &v));

    // a missing migration step is an error, not silent data loss
    fresh();
    backend.set_int(backend.ctx, CFG_SCHEMA_KEY, 0);
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_SUPPORTED, cfg_init(&backend, migs, 1, 2));
}

static void test_newer_schema_left_untouched(void)
{
    fresh();
    backend.set_int(backend.ctx, CFG_SCHEMA_KEY, CFG_SCHEMA_VERSION + 4);
    backend.set_int(backend.ctx, "disp.bright", 12);
    TEST_ASSERT_EQUAL(ESP_OK, cfg_init(&backend, NULL, 0, 0));
    int32_t v, schema;
    TEST_ASSERT_EQUAL(ESP_OK, cfg_get_int("disp.bright", &v));
    TEST_ASSERT_EQUAL(12, v);
    backend.get_int(backend.ctx, CFG_SCHEMA_KEY, &schema);
    TEST_ASSERT_EQUAL(CFG_SCHEMA_VERSION + 4, schema);
    TEST_ASSERT_EQUAL(0, store.commits);
}

static char last_key[CFG_KEY_MAX + 1];
static int notifications;

static void listener(const char *key, void *arg)
{
    TEST_ASSERT_EQUAL_PTR(&notifications, arg);
    strncpy(last_key, key, sizeof(last_key) - 1);
    notifications++;
}

static void test_listeners_and_reset(void)
{
    fresh();
    TEST_ASSERT_EQUAL(ESP_OK, cfg_init(&backend, NULL, 0, 0));
    notifications = 0;
    TEST_ASSERT_EQUAL(ESP_OK, cfg_subscribe(listener, &notifications));
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_int("led.bright", 10));
    TEST_ASSERT_EQUAL(1, notifications);
    TEST_ASSERT_EQUAL_STRING("led.bright", last_key);
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_int("led.bright", 10)); // unchanged: no notification
    TEST_ASSERT_EQUAL(1, notifications);
    TEST_ASSERT_EQUAL(ESP_OK, cfg_reset("led.bright"));
    TEST_ASSERT_EQUAL(2, notifications);
    int32_t v;
    cfg_get_int("led.bright", &v);
    TEST_ASSERT_EQUAL(128, v);
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, cfg_reset("no.such.key"));
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_str("time.tz", "Asia/Tokyo"));
    TEST_ASSERT_EQUAL(ESP_OK, cfg_reset(NULL));
    char tz[48];
    cfg_get_str("time.tz", tz, sizeof(tz));
    TEST_ASSERT_EQUAL_STRING("Europe/Berlin", tz);
    cfg_deinit();
}

void run_config_tests(void)
{
    RUN_TEST(test_item_table_consistent);
    RUN_TEST(test_defaults_and_schema_on_first_start);
    RUN_TEST(test_validation);
    RUN_TEST(test_delayed_write_and_reload);
    RUN_TEST(test_invalid_stored_values_fall_back_to_default);
    RUN_TEST(test_migration_renames_and_rescales);
    RUN_TEST(test_newer_schema_left_untouched);
    RUN_TEST(test_listeners_and_reset);
}
