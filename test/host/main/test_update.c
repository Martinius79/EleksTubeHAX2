// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the release update logic (components/update/update_logic.c).

#include <string.h>

#include "test_groups.h"
#include "unity.h"
#include "update.h"

static void test_compare_releases(void)
{
    TEST_ASSERT_EQUAL(UPDATE_NEWER, update_compare("v0.3.0", "v0.2.9"));
    TEST_ASSERT_EQUAL(UPDATE_NEWER, update_compare("v1.0.0", "v0.99.99"));
    TEST_ASSERT_EQUAL(UPDATE_NEWER, update_compare("v0.2.10", "v0.2.9"));
    TEST_ASSERT_EQUAL(UPDATE_OLDER, update_compare("v0.2.0", "v0.3.0"));
    TEST_ASSERT_EQUAL(UPDATE_SAME, update_compare("v0.2.0", "v0.2.0"));
    TEST_ASSERT_EQUAL(UPDATE_SAME, update_compare("0.2.0", "v0.2.0"));
    TEST_ASSERT_EQUAL(UPDATE_SAME, update_compare("v0.2.0", "v0.2.0-dirty"));
}

static void test_compare_prereleases_and_describe(void)
{
    TEST_ASSERT_EQUAL(UPDATE_NEWER, update_compare("v0.3.0", "v0.3.0-rc1"));
    TEST_ASSERT_EQUAL(UPDATE_OLDER, update_compare("v0.3.0-rc1", "v0.3.0"));
    TEST_ASSERT_EQUAL(UPDATE_NEWER, update_compare("v0.3.0-rc10", "v0.3.0-rc2"));
    TEST_ASSERT_EQUAL(UPDATE_NEWER, update_compare("v0.3.0-rc1", "v0.2.0"));
    // a build 4 commits after v0.3.0 is newer than v0.3.0, older than v0.3.1
    TEST_ASSERT_EQUAL(UPDATE_OLDER, update_compare("v0.3.0", "v0.3.0-4-gabc1234"));
    TEST_ASSERT_EQUAL(UPDATE_NEWER, update_compare("v0.3.1", "v0.3.0-4-gabc1234-dirty"));
    TEST_ASSERT_EQUAL(UPDATE_OLDER, update_compare("v0.3.0-rc1", "v0.3.0-rc1-2-g1234567"));
    TEST_ASSERT_EQUAL(UPDATE_NEWER, update_compare("v0.3.0-beta", "v0.3.0-alpha"));
}

static void test_compare_unknown(void)
{
    TEST_ASSERT_EQUAL(UPDATE_UNKNOWN, update_compare("v0.3.0", "a657ffc-dirty"));
    TEST_ASSERT_EQUAL(UPDATE_UNKNOWN, update_compare("v0.3.0", "a657ffc"));
    TEST_ASSERT_EQUAL(UPDATE_UNKNOWN, update_compare("latest", "v0.3.0"));
    TEST_ASSERT_EQUAL(UPDATE_UNKNOWN, update_compare("v1.2", "v1.2.0"));
    TEST_ASSERT_EQUAL(UPDATE_UNKNOWN, update_compare("v1.2.3-", "v1.2.0"));
    TEST_ASSERT_EQUAL(UPDATE_UNKNOWN, update_compare("v1.2.3x", "v1.2.0"));
    TEST_ASSERT_EQUAL(UPDATE_UNKNOWN, update_compare(NULL, "v1.2.0"));
    TEST_ASSERT_EQUAL(UPDATE_UNKNOWN, update_compare("", "v1.2.0"));
}

static void test_auto_allowed(void)
{
    TEST_ASSERT_TRUE(update_auto_allowed("v0.3.0"));
    TEST_ASSERT_TRUE(update_auto_allowed("v0.3.0-rc1"));
    TEST_ASSERT_FALSE(update_auto_allowed("v0.3.0-dirty"));
    TEST_ASSERT_FALSE(update_auto_allowed("v0.3.0-2-gabcdef0"));
    TEST_ASSERT_FALSE(update_auto_allowed("a657ffc"));
}

static const char MANIFEST[] =
    "{\"project\": \"elekstubehax2\", \"version\": \"v0.3.0\", \"published\": \"x\","
    " \"variants\": {\"esp32-8MB-dio\": {\"app\": \"elekstubehax2-esp32-8MB-dio.bin\","
    " \"size\": 1234567, \"sha256\":"
    " \"00112233445566778899aabbccddeeff00112233445566778899AABBCCDDEEFF\"}}}";

static void test_manifest(void)
{
    update_manifest_t m;
    char msg[96];
    TEST_ASSERT_EQUAL(ESP_OK, update_parse_manifest(MANIFEST, strlen(MANIFEST), "esp32-8MB-dio", &m,
                                                    msg, sizeof(msg)));
    TEST_ASSERT_EQUAL_STRING("v0.3.0", m.version);
    TEST_ASSERT_EQUAL_STRING("elekstubehax2-esp32-8MB-dio.bin", m.app);
    TEST_ASSERT_EQUAL_UINT32(1234567, m.size);
    TEST_ASSERT_EQUAL_HEX8(0x00, m.sha256[0]);
    TEST_ASSERT_EQUAL_HEX8(0x11, m.sha256[1]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, m.sha256[31]);

    TEST_ASSERT_EQUAL(
        ESP_ERR_INVALID_RESPONSE,
        update_parse_manifest(MANIFEST, strlen(MANIFEST), "esp32s3-8MB", &m, msg, sizeof(msg)));
    TEST_ASSERT_EQUAL_STRING("release v0.3.0 has no image for esp32s3-8MB", msg);
    TEST_ASSERT_EQUAL_STRING("", m.version);
}

static void check_bad(const char *json, const char *expect)
{
    update_manifest_t m;
    char msg[96];
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_RESPONSE,
                      update_parse_manifest(json, strlen(json), "v", &m, msg, sizeof(msg)));
    TEST_ASSERT_EQUAL_STRING(expect, msg);
}

static void test_manifest_errors(void)
{
    static const char sha[] = "0000000000000000000000000000000000000000000000000000000000000000";
    char buf[512];
    check_bad("<html>", "manifest is no JSON object");
    check_bad("{\"project\": \"other\"}", "manifest is not for elekstubehax2");
    check_bad("{\"project\": \"elekstubehax2\", \"version\": \"../x\"}", "bad version in manifest");
    snprintf(buf, sizeof(buf),
             "{\"project\": \"elekstubehax2\", \"version\": \"v1.0.0\", \"variants\": {\"v\":"
             " {\"app\": \"../../etc\", \"size\": 5, \"sha256\": \"%s\"}}}",
             sha);
    check_bad(buf, "bad app name in manifest");
    snprintf(buf, sizeof(buf),
             "{\"project\": \"elekstubehax2\", \"version\": \"v1.0.0\", \"variants\": {\"v\":"
             " {\"app\": \"a.bin\", \"size\": 0, \"sha256\": \"%s\"}}}",
             sha);
    check_bad(buf, "bad image size in manifest");
    snprintf(buf, sizeof(buf),
             "{\"project\": \"elekstubehax2\", \"version\": \"v1.0.0\", \"variants\": {\"v\":"
             " {\"app\": \"a.bin\", \"size\": 5, \"sha256\": \"%.63sx\"}}}",
             sha);
    check_bad(buf, "bad sha256 in manifest");
}

static void test_urls(void)
{
    char url[256];
    TEST_ASSERT_TRUE(update_repo_valid("Owner/Repo.name-2"));
    TEST_ASSERT_FALSE(update_repo_valid("Owner"));
    TEST_ASSERT_FALSE(update_repo_valid("a/b/c"));
    TEST_ASSERT_FALSE(update_repo_valid("/b"));
    TEST_ASSERT_FALSE(update_repo_valid("a/"));
    TEST_ASSERT_FALSE(update_repo_valid("a b/c"));
    TEST_ASSERT_FALSE(update_repo_valid("a/.."));
    TEST_ASSERT_EQUAL(ESP_OK, update_manifest_url("o/r", url, sizeof(url)));
    TEST_ASSERT_EQUAL_STRING("https://github.com/o/r/releases/latest/download/manifest.json", url);
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, update_manifest_url("o", url, sizeof(url)));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, update_manifest_url("o/r", url, 20));
    update_manifest_t m = {.version = "v0.3.0", .app = "elekstubehax2-esp32-4MB.bin"};
    TEST_ASSERT_EQUAL(ESP_OK, update_app_url("o/r", &m, url, sizeof(url)));
    TEST_ASSERT_EQUAL_STRING(
        "https://github.com/o/r/releases/download/v0.3.0/elekstubehax2-esp32-4MB.bin", url);
}

static void test_fresh_url(void)
{
    char url[64] = "https://github.com/o/r/releases/download/v1/a.bin";
    TEST_ASSERT_EQUAL(ESP_OK, update_fresh_url(url, sizeof(url), 0xab12));
    TEST_ASSERT_EQUAL_STRING("https://github.com/o/r/releases/download/v1/a.bin?t=0000ab12", url);
    // has a query already
    TEST_ASSERT_EQUAL(ESP_OK, update_fresh_url(url, sizeof(url), 1));
    TEST_ASSERT_EQUAL_STRING("https://github.com/o/r/releases/download/v1/a.bin?t=0000ab12", url);
    // no room: unchanged
    strcpy(url, "https://github.com/o/r");
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, update_fresh_url(url, strlen(url) + 5, 1));
    TEST_ASSERT_EQUAL_STRING("https://github.com/o/r", url);
    // signed links and self-hosted sources stay as they are
    const char *const other[] = {"https://release-assets.githubusercontent.com/x",
                                 "http://host:8000/r/manifest.json", "https://github.com.evil/x"};
    for (size_t i = 0; i < sizeof(other) / sizeof(other[0]); i++) {
        strcpy(url, other[i]);
        TEST_ASSERT_EQUAL(ESP_OK, update_fresh_url(url, sizeof(url), 1));
        TEST_ASSERT_EQUAL_STRING(other[i], url);
    }
}

static void test_add_query(void)
{
    char url[40] = "https://host:443/a/b";
    TEST_ASSERT_EQUAL(ESP_OK,
                      update_add_query(url, sizeof(url), "https://host/a/b?jwt=x.y&z=%2F#f"));
    TEST_ASSERT_EQUAL_STRING("https://host:443/a/b?jwt=x.y&z=%2F", url);
    // has one already
    TEST_ASSERT_EQUAL(ESP_OK, update_add_query(url, sizeof(url), "https://host/a/b?c"));
    TEST_ASSERT_EQUAL_STRING("https://host:443/a/b?jwt=x.y&z=%2F", url);
    strcpy(url, "https://host/a");
    TEST_ASSERT_EQUAL(ESP_OK, update_add_query(url, sizeof(url), "/a"));
    TEST_ASSERT_EQUAL_STRING("https://host/a", url);
    // "?1" needs 17 bytes with the end
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, update_add_query(url, 16, "/a?1"));
    TEST_ASSERT_EQUAL_STRING("https://host/a", url);
    TEST_ASSERT_EQUAL(ESP_OK, update_add_query(url, 17, "/a?1"));
    TEST_ASSERT_EQUAL_STRING("https://host/a?1", url);
}

static void test_base_url_source(void)
{
    char url[256];
    TEST_ASSERT_TRUE(update_repo_valid("http://host:8000/"));
    TEST_ASSERT_TRUE(update_repo_valid("https://example.org/fw/stable/"));
    TEST_ASSERT_FALSE(update_repo_valid("http://host:8000")); // no directory
    TEST_ASSERT_FALSE(update_repo_valid("http:///x/"));
    TEST_ASSERT_FALSE(update_repo_valid("http://"));
    TEST_ASSERT_FALSE(update_repo_valid("ftp://host/"));
    TEST_ASSERT_FALSE(update_repo_valid("http://ho st/"));
    TEST_ASSERT_FALSE(update_repo_valid("http://host/?a=/"));
    TEST_ASSERT_EQUAL(ESP_OK, update_manifest_url("http://host:8000/r/", url, sizeof(url)));
    TEST_ASSERT_EQUAL_STRING("http://host:8000/r/manifest.json", url);
    update_manifest_t m = {.version = "v0.3.0", .app = "elekstubehax2-esp32-4MB.bin"};
    TEST_ASSERT_EQUAL(ESP_OK, update_app_url("http://host:8000/r/", &m, url, sizeof(url)));
    TEST_ASSERT_EQUAL_STRING("http://host:8000/r/elekstubehax2-esp32-4MB.bin", url);
}

static void test_plan(void)
{
    const int64_t day = UPDATE_CHECK_INTERVAL_S;
    // manual: never on its own
    TEST_ASSERT_EQUAL(UPDATE_DO_NOTHING, update_plan(UPDATE_MODE_MANUAL, day, -1, 3, true, true));
    // not right after the start
    TEST_ASSERT_EQUAL(UPDATE_DO_NOTHING, update_plan(UPDATE_MODE_NOTIFY, 10, -1, 12, false, true));
    TEST_ASSERT_EQUAL(UPDATE_DO_CHECK, update_plan(UPDATE_MODE_NOTIFY, 600, -1, 12, false, true));
    TEST_ASSERT_EQUAL(UPDATE_DO_NOTHING,
                      update_plan(UPDATE_MODE_NOTIFY, 600 + day - 1, 600, 12, false, true));
    TEST_ASSERT_EQUAL(UPDATE_DO_CHECK,
                      update_plan(UPDATE_MODE_NOTIFY, 600 + day, 600, 12, false, true));
    // notify never installs
    TEST_ASSERT_EQUAL(UPDATE_DO_NOTHING, update_plan(UPDATE_MODE_NOTIFY, 900, 600, 3, true, true));
    // auto installs at night only, and only over a clean release build
    TEST_ASSERT_EQUAL(UPDATE_DO_INSTALL, update_plan(UPDATE_MODE_AUTO, 900, 600, 2, true, true));
    TEST_ASSERT_EQUAL(UPDATE_DO_INSTALL, update_plan(UPDATE_MODE_AUTO, 900, 600, 4, true, true));
    TEST_ASSERT_EQUAL(UPDATE_DO_NOTHING, update_plan(UPDATE_MODE_AUTO, 900, 600, 5, true, true));
    TEST_ASSERT_EQUAL(UPDATE_DO_NOTHING, update_plan(UPDATE_MODE_AUTO, 900, 600, 1, true, true));
    TEST_ASSERT_EQUAL(UPDATE_DO_NOTHING, update_plan(UPDATE_MODE_AUTO, 900, 600, -1, true, true));
    TEST_ASSERT_EQUAL(UPDATE_DO_NOTHING, update_plan(UPDATE_MODE_AUTO, 900, 600, 3, true, false));
    TEST_ASSERT_EQUAL(UPDATE_DO_NOTHING, update_plan(UPDATE_MODE_AUTO, 900, 600, 3, false, true));
}

void run_update_tests(void)
{
    RUN_TEST(test_compare_releases);
    RUN_TEST(test_compare_prereleases_and_describe);
    RUN_TEST(test_compare_unknown);
    RUN_TEST(test_auto_allowed);
    RUN_TEST(test_manifest);
    RUN_TEST(test_manifest_errors);
    RUN_TEST(test_urls);
    RUN_TEST(test_fresh_url);
    RUN_TEST(test_add_query);
    RUN_TEST(test_base_url_source);
    RUN_TEST(test_plan);
}
