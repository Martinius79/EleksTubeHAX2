// SPDX-License-Identifier: GPL-3.0-or-later
// Pure part of the release update (P5.2): versions, manifest, URLs, schedule.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "update.h"

typedef struct {
    bool ok;
    long num[3];
    char pre[17]; // pre-release identifier ("rc1"), "" for a release
    long ahead;   // commits after the tag
    bool dirty;
} version_t;

static bool parse_number(const char **p, long *out)
{
    if (!isdigit((unsigned char)**p)) {
        return false;
    }
    char *end;
    *out = strtol(*p, &end, 10);
    *p = end;
    return *out >= 0 && *out < 100000;
}

/** "-<digits>-g<hex>" at the end of s[0..len): the git describe suffix. Returns its start. */
static size_t describe_suffix(const char *s, size_t len, long *ahead)
{
    size_t i = len;
    while (i > 0 && isxdigit((unsigned char)s[i - 1])) {
        i--;
    }
    if (i == len || i < 2 || s[i - 1] != 'g' || s[i - 2] != '-') {
        return len;
    }
    size_t hash = i - 2;
    size_t j = hash;
    while (j > 0 && isdigit((unsigned char)s[j - 1])) {
        j--;
    }
    if (j == hash || j == 0 || s[j - 1] != '-') {
        return len;
    }
    *ahead = strtol(s + j, NULL, 10);
    return j - 1;
}

static version_t parse_version(const char *s)
{
    version_t v = {0};
    if (!s) {
        return v;
    }
    size_t len = strlen(s);
    if (len >= 6 && strcmp(s + len - 6, "-dirty") == 0) {
        v.dirty = true;
        len -= 6;
    }
    len = describe_suffix(s, len, &v.ahead);
    const char *p = s;
    const char *end = s + len;
    if (p < end && (*p == 'v' || *p == 'V')) {
        p++;
    }
    for (int i = 0; i < 3; i++) {
        if (i > 0) {
            if (p >= end || *p != '.') {
                return v;
            }
            p++;
        }
        if (p >= end || !parse_number(&p, &v.num[i]) || p > end) {
            return v;
        }
    }
    if (p < end) {
        size_t n = (size_t)(end - p - 1);
        if (*p != '-' || n == 0 || n >= sizeof(v.pre)) {
            return v;
        }
        for (size_t i = 0; i < n; i++) {
            char c = p[1 + i];
            if (!isalnum((unsigned char)c) && c != '.') {
                return v;
            }
            v.pre[i] = c;
        }
    }
    v.ok = true;
    return v;
}

/** Compare pre-release identifiers, digit runs by value ("rc2" < "rc10"). */
static int natural_cmp(const char *a, const char *b)
{
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            char *ea, *eb;
            long x = strtol(a, &ea, 10), y = strtol(b, &eb, 10);
            if (x != y) {
                return x < y ? -1 : 1;
            }
            a = ea;
            b = eb;
        } else {
            if (*a != *b) {
                return (unsigned char)*a < (unsigned char)*b ? -1 : 1;
            }
            a++;
            b++;
        }
    }
    return *a ? 1 : *b ? -1 : 0;
}

update_cmp_t update_compare(const char *candidate, const char *running)
{
    version_t c = parse_version(candidate), r = parse_version(running);
    if (!c.ok || !r.ok) {
        return UPDATE_UNKNOWN;
    }
    for (int i = 0; i < 3; i++) {
        if (c.num[i] != r.num[i]) {
            return c.num[i] > r.num[i] ? UPDATE_NEWER : UPDATE_OLDER;
        }
    }
    if (strcmp(c.pre, r.pre) != 0) {
        if (!c.pre[0] || !r.pre[0]) {
            return c.pre[0] ? UPDATE_OLDER : UPDATE_NEWER; // the release is newer than its rc
        }
        return natural_cmp(c.pre, r.pre) > 0 ? UPDATE_NEWER : UPDATE_OLDER;
    }
    if (c.ahead != r.ahead) {
        return c.ahead > r.ahead ? UPDATE_NEWER : UPDATE_OLDER;
    }
    return UPDATE_SAME;
}

bool update_auto_allowed(const char *running)
{
    version_t r = parse_version(running);
    return r.ok && !r.dirty && r.ahead == 0;
}

static bool safe_name(const char *s, size_t max)
{
    size_t n = strlen(s);
    if (n == 0 || n > max || s[0] == '.') {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!isalnum((unsigned char)c) && c != '.' && c != '-' && c != '_' && c != '+') {
            return false;
        }
    }
    return true;
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    c = (char)tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

#define FAIL(...)                                                                                  \
    do {                                                                                           \
        snprintf(msg, msg_size, __VA_ARGS__);                                                      \
        err = ESP_ERR_INVALID_RESPONSE;                                                            \
        goto out;                                                                                  \
    } while (0)

esp_err_t update_parse_manifest(const char *json, size_t len, const char *variant,
                                update_manifest_t *out, char *msg, size_t msg_size)
{
    esp_err_t err = ESP_OK;
    memset(out, 0, sizeof(*out));
    msg[0] = '\0';
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!cJSON_IsObject(root)) {
        FAIL("manifest is no JSON object");
    }
    const char *project = cJSON_GetStringValue(cJSON_GetObjectItem(root, "project"));
    if (!project || strcmp(project, UPDATE_PROJECT) != 0) {
        FAIL("manifest is not for " UPDATE_PROJECT);
    }
    const char *version = cJSON_GetStringValue(cJSON_GetObjectItem(root, "version"));
    if (!version || !safe_name(version, sizeof(out->version) - 1)) {
        FAIL("bad version in manifest");
    }
    cJSON *entry = cJSON_GetObjectItem(cJSON_GetObjectItem(root, "variants"), variant);
    if (!cJSON_IsObject(entry)) {
        FAIL("release %s has no image for %s", version, variant);
    }
    const char *app = cJSON_GetStringValue(cJSON_GetObjectItem(entry, "app"));
    cJSON *size = cJSON_GetObjectItem(entry, "size");
    const char *sha = cJSON_GetStringValue(cJSON_GetObjectItem(entry, "sha256"));
    if (!app || !safe_name(app, sizeof(out->app) - 1)) {
        FAIL("bad app name in manifest");
    }
    if (!cJSON_IsNumber(size) || size->valuedouble < 1 || size->valuedouble > 16 * 1024 * 1024) {
        FAIL("bad image size in manifest");
    }
    if (!sha || strlen(sha) != 64) {
        FAIL("bad sha256 in manifest");
    }
    for (int i = 0; i < 32; i++) {
        int hi = hex_value(sha[2 * i]), lo = hex_value(sha[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            FAIL("bad sha256 in manifest");
        }
        out->sha256[i] = (uint8_t)(hi << 4 | lo);
    }
    strcpy(out->version, version);
    strcpy(out->app, app);
    out->size = (uint32_t)size->valuedouble;
out:
    cJSON_Delete(root);
    if (err != ESP_OK) {
        memset(out, 0, sizeof(*out)); // nothing half-filled leaves this function
    }
    return err;
}

/** "http://..." or "https://..." ending in '/', printable ASCII without spaces or quotes. */
static bool base_url(const char *s)
{
    size_t n = strlen(s);
    size_t host = strncmp(s, "http://", 7) == 0 ? 7 : strncmp(s, "https://", 8) == 0 ? 8 : 0;
    if (!host || n <= host + 1 || s[host] == '/' || s[n - 1] != '/') {
        return false; // needs a host and must name a directory
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c <= ' ' || c >= 0x7F || c == '"' || c == '\'' || c == '<' || c == '>' || c == '?' ||
            c == '#') {
            return false;
        }
    }
    return true;
}

static bool github_repo(const char *repo)
{
    const char *slash = strchr(repo, '/');
    if (!slash || strchr(slash + 1, '/')) {
        return false;
    }
    char owner[64];
    size_t n = (size_t)(slash - repo);
    if (n == 0 || n >= sizeof(owner)) {
        return false;
    }
    memcpy(owner, repo, n);
    owner[n] = '\0';
    return safe_name(owner, 39) && safe_name(slash + 1, 100);
}

bool update_repo_valid(const char *repo)
{
    return repo && (github_repo(repo) || base_url(repo));
}

static esp_err_t fit(int n, size_t size)
{
    return n > 0 && (size_t)n < size ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

esp_err_t update_manifest_url(const char *repo, char *out, size_t size)
{
    if (!update_repo_valid(repo)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (base_url(repo)) {
        return fit(snprintf(out, size, "%smanifest.json", repo), size);
    }
    return fit(
        snprintf(out, size, "https://github.com/%s/releases/latest/download/manifest.json", repo),
        size);
}

esp_err_t update_app_url(const char *repo, const update_manifest_t *m, char *out, size_t size)
{
    if (!update_repo_valid(repo) || !safe_name(m->version, sizeof(m->version) - 1) ||
        !safe_name(m->app, sizeof(m->app) - 1)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (base_url(repo)) {
        return fit(snprintf(out, size, "%s%s", repo, m->app), size);
    }
    return fit(snprintf(out, size, "https://github.com/%s/releases/download/%s/%s", repo,
                        m->version, m->app),
               size);
}

esp_err_t update_fresh_url(char *url, size_t size, uint32_t nonce)
{
    static const char *const hosts[] = {"https://github.com/", "https://github.com:443/"};
    bool github = false;
    for (size_t i = 0; i < sizeof(hosts) / sizeof(hosts[0]); i++) {
        github = github || strncmp(url, hosts[i], strlen(hosts[i])) == 0;
    }
    if (!github || strchr(url, '?')) {
        return ESP_OK;
    }
    size_t len = strlen(url);
    esp_err_t err =
        fit(snprintf(url + len, size - len, "?t=%08lx", (unsigned long)nonce), size - len);
    if (err != ESP_OK) {
        url[len] = '\0';
    }
    return err;
}

esp_err_t update_add_query(char *url, size_t size, const char *location)
{
    const char *query = strchr(location, '?');
    if (!query || strchr(url, '?')) {
        return ESP_OK;
    }
    size_t len = strlen(url), add = strcspn(query, "#");
    if (len + add >= size) {
        return ESP_ERR_INVALID_SIZE;
    }
    memcpy(url + len, query, add);
    url[len + add] = '\0';
    return ESP_OK;
}

update_action_t update_plan(update_mode_t mode, int64_t uptime_s, int64_t last_check_s,
                            int local_hour, bool available, bool auto_ok)
{
    if (mode == UPDATE_MODE_MANUAL || uptime_s < UPDATE_FIRST_CHECK_S) {
        return UPDATE_DO_NOTHING;
    }
    if (mode == UPDATE_MODE_AUTO && available && auto_ok && local_hour >= UPDATE_NIGHT_FROM &&
        local_hour < UPDATE_NIGHT_TO) {
        return UPDATE_DO_INSTALL;
    }
    if (last_check_s < 0 || uptime_s - last_check_s >= UPDATE_CHECK_INTERVAL_S) {
        return UPDATE_DO_CHECK;
    }
    return UPDATE_DO_NOTHING;
}
