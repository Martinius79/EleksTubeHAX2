// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the pure part of the REST API (components/api/api_config.c).

#include <stdlib.h>
#include <string.h>

#include "api.h"
#include "cJSON.h"
#include "config.h"
#include "test_groups.h"
#include "unity.h"

static cfg_backend_t backend;
static cfg_mem_store_t store;

static void setup(void)
{
    cfg_deinit();
    memset(&store, 0, sizeof(store));
    cfg_backend_mem(&backend, &store);
    TEST_ASSERT_EQUAL(ESP_OK, cfg_init(&backend, NULL, 0, 0));
}

static esp_err_t patch(const char *json, char *msg)
{
    return api_config_patch(json, strlen(json), msg, 96);
}

static void test_values_leave_secrets_out(void)
{
    setup();
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_str("wifi.pass", "hunter22"));
    char *text = api_config_json();
    TEST_ASSERT_NOT_NULL(text);
    TEST_ASSERT_NULL(strstr(text, "hunter22"));
    cJSON *o = cJSON_Parse(text);
    free(text);
    TEST_ASSERT_TRUE(cJSON_IsObject(o));
    TEST_ASSERT_NULL(cJSON_GetObjectItem(o, "wifi.pass"));
    TEST_ASSERT_NULL(cJSON_GetObjectItem(o, "api.pass"));
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(o, "clock.24h")));
    TEST_ASSERT_EQUAL_STRING("pool.ntp.org", cJSON_GetObjectItem(o, "time.ntp")->valuestring);
    TEST_ASSERT_EQUAL(255, cJSON_GetObjectItem(o, "disp.bright")->valueint);
    cJSON_Delete(o);
}

static void test_schema_describes_items(void)
{
    setup();
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_str("wifi.pass", "hunter22"));
    cJSON *a = cJSON_CreateArray();
    for (size_t i = 0; i < cfg_item_count(); i++) {
        char *text = api_config_schema_item(i);
        TEST_ASSERT_NOT_NULL(text);
        TEST_ASSERT_NULL(strstr(text, "hunter22"));
        cJSON_AddItemToArray(a, cJSON_Parse(text));
        free(text);
    }
    TEST_ASSERT_EQUAL(cfg_item_count(), cJSON_GetArraySize(a));
    TEST_ASSERT_NULL(api_config_schema_item(cfg_item_count()));
    bool seen_pass = false, seen_bright = false;
    const cJSON *e;
    cJSON_ArrayForEach(e, a)
    {
        const char *key = cJSON_GetObjectItem(e, "key")->valuestring;
        if (strcmp(key, "wifi.pass") == 0) {
            seen_pass = true;
            TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(e, "secret")));
            TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(e, "set")));
            TEST_ASSERT_NULL(cJSON_GetObjectItem(e, "value"));
        } else if (strcmp(key, "disp.bright") == 0) {
            seen_bright = true;
            TEST_ASSERT_EQUAL_STRING("int", cJSON_GetObjectItem(e, "type")->valuestring);
            TEST_ASSERT_EQUAL(0, cJSON_GetObjectItem(e, "min")->valueint);
            TEST_ASSERT_EQUAL(255, cJSON_GetObjectItem(e, "max")->valueint);
            TEST_ASSERT_EQUAL(255, cJSON_GetObjectItem(e, "value")->valueint);
        }
    }
    TEST_ASSERT_TRUE(seen_pass && seen_bright);
    cJSON_Delete(a);
}

static void test_patch_sets_and_resets(void)
{
    setup();
    char msg[96];
    TEST_ASSERT_EQUAL(ESP_OK, patch("{\"clock.24h\":false,\"disp.bright\":100,"
                                    "\"time.ntp\":\"de.pool.ntp.org\"}",
                                    msg));
    bool b = true;
    int32_t v = 0;
    char s[CFG_STR_MAX];
    cfg_get_bool("clock.24h", &b);
    cfg_get_int("disp.bright", &v);
    cfg_get_str("time.ntp", s, sizeof(s));
    TEST_ASSERT_FALSE(b);
    TEST_ASSERT_EQUAL(100, v);
    TEST_ASSERT_EQUAL_STRING("de.pool.ntp.org", s);
    TEST_ASSERT_EQUAL(ESP_OK, patch("{\"disp.bright\":null}", msg)); // null = default
    cfg_get_int("disp.bright", &v);
    TEST_ASSERT_EQUAL(255, v);
    TEST_ASSERT_EQUAL(ESP_OK, patch("{}", msg));
}

static bool known_face(const char *name)
{
    return strcmp(name, "minimal") == 0 || strcmp(name, "nixie-glow") == 0;
}

static void test_patch_refuses_unknown_faces(void)
{
    setup();
    char msg[96];
    TEST_ASSERT_EQUAL(ESP_OK, patch("{\"clock.face\":\"anything\"}", msg)); // no check set
    api_set_face_check(known_face);
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, patch("{\"clock.face\":\"does-not-exist\"}", msg));
    TEST_ASSERT_EQUAL_STRING("clock.face: unknown clock face", msg);
    TEST_ASSERT_EQUAL(ESP_OK, patch("{\"clock.face\":\"nixie-glow\"}", msg));
    char face[32];
    cfg_get_str("clock.face", face, sizeof(face));
    TEST_ASSERT_EQUAL_STRING("nixie-glow", face);
    TEST_ASSERT_EQUAL(ESP_OK, patch("{\"clock.face\":null}", msg)); // back to the default
    api_set_face_check(NULL);
}

static void test_patch_is_all_or_nothing(void)
{
    setup();
    char msg[96];
    int32_t v = 0;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, patch("{\"disp.bright\":100,\"clock.24h\":1}", msg));
    TEST_ASSERT_EQUAL_STRING("clock.24h: expected true or false", msg);
    cfg_get_int("disp.bright", &v);
    TEST_ASSERT_EQUAL(255, v); // the valid first value was not applied either
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, patch("{\"disp.bright\":256}", msg));
    TEST_ASSERT_EQUAL_STRING("disp.bright: expected an integer 0..255", msg);
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, patch("{\"disp.bright\":10.5}", msg));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, patch("{\"disp.bright\":\"10\"}", msg));
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, patch("{\"no.such\":1}", msg));
    TEST_ASSERT_EQUAL_STRING("no.such: unknown setting", msg);
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG,
                      patch("{\"dev.name\":\"0123456789012345678901234567890123\"}", msg));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, patch("{\"time.tz\":\"Mars/Olympus\"}", msg));
    TEST_ASSERT_EQUAL_STRING("time.tz: unknown time zone", msg);
    TEST_ASSERT_EQUAL(ESP_OK, patch("{\"time.tz\":\"America/New_York\"}", msg));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, patch("[1,2]", msg));
    TEST_ASSERT_EQUAL_STRING("expected a JSON object", msg);
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, patch("{\"disp.bright\":", msg));
}

static void test_base64(void)
{
    unsigned char out[16];
    TEST_ASSERT_EQUAL(5, api_base64_decode("aGVsbG8=", out, sizeof(out)));
    TEST_ASSERT_EQUAL_MEMORY("hello", out, 5);
    TEST_ASSERT_EQUAL(5, api_base64_decode("aGVsbG8", out, sizeof(out))); // padding optional
    TEST_ASSERT_EQUAL(0, api_base64_decode("", out, sizeof(out)));
    TEST_ASSERT_EQUAL(-1, api_base64_decode("aGV*bG8=", out, sizeof(out)));
    TEST_ASSERT_EQUAL(-1, api_base64_decode("a", out, sizeof(out)));
    TEST_ASSERT_EQUAL(-1, api_base64_decode("aGVsbG8=", out, 4)); // too small
}

static void test_auth(void)
{
    // "admin:secret" and ":secret" and "admin:secre"
    TEST_ASSERT_TRUE(api_auth_ok(NULL, ""));
    TEST_ASSERT_TRUE(api_auth_ok("Basic YWRtaW46c2VjcmV0", "secret"));
    TEST_ASSERT_TRUE(api_auth_ok("Basic OnNlY3JldA==", "secret"));
    TEST_ASSERT_FALSE(api_auth_ok("Basic YWRtaW46c2VjcmU=", "secret"));
    TEST_ASSERT_FALSE(api_auth_ok("Basic YWRtaW46c2VjcmV0", "secret2"));
    TEST_ASSERT_FALSE(api_auth_ok(NULL, "secret"));
    TEST_ASSERT_FALSE(api_auth_ok("Bearer YWRtaW46c2VjcmV0", "secret"));
    TEST_ASSERT_FALSE(api_auth_ok("Basic c2VjcmV0", "secret")); // no colon
}

void run_api_tests(void)
{
    RUN_TEST(test_values_leave_secrets_out);
    RUN_TEST(test_schema_describes_items);
    RUN_TEST(test_patch_sets_and_resets);
    RUN_TEST(test_patch_is_all_or_nothing);
    RUN_TEST(test_patch_refuses_unknown_faces);
    RUN_TEST(test_base64);
    RUN_TEST(test_auth);
    cfg_deinit();
}
