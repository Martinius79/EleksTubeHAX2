// SPDX-License-Identifier: GPL-3.0-or-later
// Firmware update from GitHub Releases on the chips (P5.2, D-027): HTTPS with the certificate
// bundle, redirects to GitHub's download host, the app image streamed through the ota
// component (header check, rollback) while its SHA-256 is computed.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "config.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net.h"
#include "ota.h"
#include "psa/crypto.h"
#include "sdkconfig.h"
#include "update.h"

static const char *TAG = "update";

#define MANIFEST_MAX   8192
#define CHUNK          4096
#define TIMER_PERIOD_S 300
#define MAX_REDIRECTS  5
#define JOB_STACK      8192
#define URL_MAX        2048 // redirect targets carry signed query strings
#define HTTP_TRIES     3
#define RETRY_MS       3000

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static struct {
    const char *state;
    bool busy;
    bool installing;
    char latest[33];
    bool available;
    int64_t checked;      // Unix time
    int64_t last_check_s; // uptime, -1: none
    uint32_t done, total;
    char error[96];
} s = {.state = "idle", .last_check_s = -1};

static void (*s_on_change)(void);

static void changed(void)
{
    if (s_on_change) {
        s_on_change();
    }
}

static int64_t uptime_s(void)
{
    return esp_timer_get_time() / 1000000;
}

static const char *running_version(void)
{
    static char version[33];
    if (!version[0]) {
        ota_status_t st;
        ota_get_status(&st);
        strlcpy(version, st.version, sizeof(version));
    }
    return version;
}

static void set_state(const char *state)
{
    portENTER_CRITICAL(&s_lock);
    s.state = state;
    portEXIT_CRITICAL(&s_lock);
    changed();
}

static void set_error(const char *msg)
{
    ESP_LOGW(TAG, "%s", msg);
    portENTER_CRITICAL(&s_lock);
    strlcpy(s.error, msg, sizeof(s.error));
    portEXIT_CRITICAL(&s_lock);
}

/** Keep the Location header (URL_MAX bytes at user_data, "" if it is longer). */
static esp_err_t on_http(esp_http_client_event_t *e)
{
    if (e->event_id == HTTP_EVENT_ON_HEADER && strcasecmp(e->header_key, "Location") == 0) {
        char *location = e->user_data;
        if (location && strlcpy(location, e->header_value, URL_MAX) >= URL_MAX) {
            location[0] = '\0';
        }
    }
    return ESP_OK;
}

static esp_http_client_handle_t http_client(const char *url, char *location)
{
    location[0] = '\0';
    const esp_http_client_config_t cfg = {
        .url = url,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
        .buffer_size = 2048,
        .buffer_size_tx = 2048, // GitHub's download URLs are long
        .user_agent = "EleksTubeHAX2",
        .event_handler = on_http,
        .user_data = location,
    };
    return esp_http_client_init(&cfg);
}

/**
 * GET `url`, following redirects; on success the body is ready to read. Every redirect gets a
 * new client: esp_http_client keeps the transport of the first scheme across
 * esp_http_client_set_redirection(), so an http -> https redirect would talk plain TCP to 443.
 * ESP_ERR_TIMEOUT: a failure that may pass (connection, server error).
 */
static esp_err_t http_try(const char *url, const char *what, esp_http_client_handle_t *out,
                          int64_t *length, char *msg, size_t msg_size)
{
    esp_http_client_handle_t c = NULL;
    char *next = malloc(URL_MAX), *location = malloc(URL_MAX);
    if (next && location) {
        strlcpy(next, url, URL_MAX);
        update_fresh_url(next, URL_MAX, esp_random());
        c = http_client(next, location);
    }
    esp_err_t err = c ? ESP_OK : ESP_ERR_NO_MEM;
    for (int i = 0; err == ESP_OK; i++) {
        err = esp_http_client_open(c, 0);
        if (err != ESP_OK) {
            snprintf(msg, msg_size, "connection failed: %s", esp_err_to_name(err));
            err = ESP_ERR_TIMEOUT;
            break;
        }
        if (esp_http_client_fetch_headers(c) < 0) {
            err = ESP_ERR_TIMEOUT;
            snprintf(msg, msg_size, "no answer from the server");
            break;
        }
        int status = esp_http_client_get_status_code(c);
        if (status == 200) {
            *length = esp_http_client_get_content_length(c);
            *out = c;
            free(next);
            esp_http_client_set_user_data(c, NULL); // no more headers to come
            free(location);
            return ESP_OK;
        }
        if (status != 301 && status != 302 && status != 303 && status != 307 && status != 308) {
            // 618: GitHub's download host does not accept the signature of the link
            err = status == 404 ? ESP_ERR_NOT_FOUND : status >= 500 ? ESP_ERR_TIMEOUT : ESP_FAIL;
            snprintf(msg, msg_size, "%s not found (HTTP 404)", what);
            if (status != 404) {
                snprintf(msg, msg_size, "HTTP %d", status);
            }
            break;
        }
        if (i == MAX_REDIRECTS) {
            err = ESP_FAIL;
            snprintf(msg, msg_size, "too many redirects");
            break;
        }
        // set_redirection checks the target (no https -> http downgrade) and resolves it
        err = esp_http_client_set_redirection(c);
        if (err == ESP_OK) {
            err = esp_http_client_get_url(c, next, URL_MAX);
        }
        if (err == ESP_OK) {
            err = location[0] ? update_add_query(next, URL_MAX, location) : ESP_ERR_INVALID_SIZE;
        }
        if (err != ESP_OK) {
            snprintf(msg, msg_size, "bad redirect: %s", esp_err_to_name(err));
            break;
        }
        esp_http_client_cleanup(c);
        update_fresh_url(next, URL_MAX, esp_random());
        c = http_client(next, location);
        err = c ? ESP_OK : ESP_ERR_NO_MEM;
    }
    if (err == ESP_ERR_NO_MEM) {
        snprintf(msg, msg_size, "out of memory");
    }
    if (c) {
        esp_http_client_cleanup(c);
    }
    free(next);
    free(location);
    return err;
}

/** http_try(), again after failures that may pass. */
static esp_err_t http_open(const char *url, const char *what, esp_http_client_handle_t *out,
                           int64_t *length, char *msg, size_t msg_size)
{
    for (int i = 1;; i++) {
        esp_err_t err = http_try(url, what, out, length, msg, msg_size);
        if (err == ESP_OK) {
            msg[0] = '\0';
        }
        if (err != ESP_ERR_TIMEOUT || i == HTTP_TRIES) {
            return err;
        }
        ESP_LOGW(TAG, "%s, trying again", msg);
        vTaskDelay(pdMS_TO_TICKS(RETRY_MS));
    }
}

/** Read the release manifest and update the status. */
static esp_err_t check(update_manifest_t *m, char *msg, size_t msg_size)
{
    char repo[64], url[160];
    msg[0] = '\0';
    if (cfg_get_str("upd.repo", repo, sizeof(repo)) != ESP_OK ||
        update_manifest_url(repo, url, sizeof(url)) != ESP_OK) {
        snprintf(msg, msg_size, "upd.repo is not owner/name");
        return ESP_ERR_INVALID_ARG;
    }
    esp_http_client_handle_t c;
    int64_t len = 0;
    ESP_LOGI(TAG, "checking %s", url);
    esp_err_t err = http_open(url, "release", &c, &len, msg, msg_size);
    if (err != ESP_OK) {
        return err;
    }
    char *body = malloc(MANIFEST_MAX);
    int n = 0;
    if (!body) {
        err = ESP_ERR_NO_MEM;
    } else {
        int r;
        while (n < MANIFEST_MAX && (r = esp_http_client_read(c, body + n, MANIFEST_MAX - n)) > 0) {
            n += r;
        }
        if (n >= MANIFEST_MAX || (len > 0 && n != len)) {
            err = ESP_ERR_INVALID_SIZE;
            snprintf(msg, msg_size, "manifest too large or cut off");
        }
    }
    esp_http_client_cleanup(c);
    if (err == ESP_OK) {
        err = update_parse_manifest(body, (size_t)n, CONFIG_APP_VARIANT, m, msg, msg_size);
    }
    free(body);
    if (err != ESP_OK) {
        return err;
    }
    update_cmp_t cmp = update_compare(m->version, running_version());
    // over a development build any release may be installed by hand, never an older release
    bool available =
        cmp == UPDATE_NEWER ||
        (cmp == UPDATE_UNKNOWN && update_compare(m->version, m->version) == UPDATE_SAME &&
         strcmp(m->version, running_version()) != 0);
    time_t now = time(NULL);
    portENTER_CRITICAL(&s_lock);
    strlcpy(s.latest, m->version, sizeof(s.latest));
    s.available = available;
    s.checked = now > 1600000000 ? (int64_t)now : 0;
    s.last_check_s = uptime_s();
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "newest release %s, running %s%s", m->version, running_version(),
             available ? ": update available" : "");
    return ESP_OK;
}

/** Download the app image of `m` into the other slot and verify it. */
static esp_err_t install(const update_manifest_t *m, char *msg, size_t msg_size)
{
    char repo[64], url[256];
    cfg_get_str("upd.repo", repo, sizeof(repo));
    esp_err_t err = update_app_url(repo, m, url, sizeof(url));
    if (err != ESP_OK) {
        snprintf(msg, msg_size, "bad download URL");
        return err;
    }
    ESP_LOGI(TAG, "downloading %s (%u bytes)", url, (unsigned)m->size);
    esp_http_client_handle_t c;
    int64_t len = 0;
    err = http_open(url, "image", &c, &len, msg, msg_size);
    if (err != ESP_OK) {
        return err;
    }
    if (len >= 0 && len != m->size) {
        esp_http_client_cleanup(c);
        snprintf(msg, msg_size, "image is %lld bytes, manifest says %u", (long long)len,
                 (unsigned)m->size);
        return ESP_ERR_INVALID_SIZE;
    }
    uint8_t *buf = malloc(CHUNK);
    psa_hash_operation_t hash = PSA_HASH_OPERATION_INIT;
    if (!buf || psa_hash_setup(&hash, PSA_ALG_SHA_256) != PSA_SUCCESS) {
        free(buf);
        esp_http_client_cleanup(c);
        snprintf(msg, msg_size, "out of memory");
        return ESP_ERR_NO_MEM;
    }
    err = ota_begin(m->size);
    bool begun = err == ESP_OK;
    if (!begun) {
        snprintf(msg, msg_size,
                 err == ESP_ERR_INVALID_STATE ? "another update is running" : "cannot start: %s",
                 esp_err_to_name(err));
    }
    portENTER_CRITICAL(&s_lock);
    s.done = 0;
    s.total = m->size;
    portEXIT_CRITICAL(&s_lock);
    uint32_t done = 0;
    int64_t t0 = esp_timer_get_time();
    unsigned logged = 0, told = 0;
    while (err == ESP_OK && done < m->size) {
        int n = esp_http_client_read(c, (char *)buf, CHUNK);
        if (n <= 0) {
            err = ESP_ERR_TIMEOUT;
            snprintf(msg, msg_size, "download stopped at %u of %u bytes", (unsigned)done,
                     (unsigned)m->size);
            break;
        }
        if ((uint32_t)n > m->size - done) {
            err = ESP_ERR_INVALID_SIZE;
            snprintf(msg, msg_size, "image larger than announced");
            break;
        }
        psa_hash_update(&hash, buf, (size_t)n);
        err = ota_write(buf, (size_t)n, msg, msg_size);
        done += (uint32_t)n;
        portENTER_CRITICAL(&s_lock);
        s.done = done;
        portEXIT_CRITICAL(&s_lock);
        unsigned pct = (unsigned)((uint64_t)done * 100 / m->size);
        if (pct / 10 != told / 10) {
            told = pct;
            changed();
        }
        if (pct / 25 != logged / 25) {
            logged = pct;
            ESP_LOGI(TAG, "%u %%", pct);
        }
    }
    esp_http_client_cleanup(c);
    free(buf);
    uint8_t digest[32];
    size_t digest_len = 0;
    if (psa_hash_finish(&hash, digest, sizeof(digest), &digest_len) != PSA_SUCCESS) {
        psa_hash_abort(&hash);
        if (err == ESP_OK) {
            err = ESP_FAIL;
            snprintf(msg, msg_size, "hash failed");
        }
    }
    if (err == ESP_OK && memcmp(digest, m->sha256, sizeof(digest)) != 0) {
        err = ESP_ERR_INVALID_CRC;
        snprintf(msg, msg_size, "SHA-256 differs from the manifest");
    }
    if (err != ESP_OK) {
        if (!msg[0]) {
            snprintf(msg, msg_size, "%s", esp_err_to_name(err));
        }
        if (begun) {
            ota_abort();
        }
        return err;
    }
    char version[33];
    err = ota_finish(version, sizeof(version), msg, msg_size);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "firmware %s installed in %lld s", version,
                 (long long)((esp_timer_get_time() - t0) / 1000000));
    }
    return err;
}

static void job(void *arg)
{
    bool do_install = arg != NULL;
    update_manifest_t m;
    char msg[96] = "";
    portENTER_CRITICAL(&s_lock);
    s.state = "checking";
    s.installing = do_install;
    s.done = 0;
    s.total = 0;
    s.error[0] = '\0';
    portEXIT_CRITICAL(&s_lock);
    changed();
    esp_err_t err = check(&m, msg, sizeof(msg));
    if (err == ESP_OK && do_install) {
        portENTER_CRITICAL(&s_lock);
        bool available = s.available;
        portEXIT_CRITICAL(&s_lock);
        if (!available) {
            err = ESP_ERR_NOT_FOUND;
            snprintf(msg, sizeof(msg), "no newer release than %s", running_version());
        } else {
            set_state("downloading");
            err = install(&m, msg, sizeof(msg));
        }
    }
    if (err != ESP_OK) {
        set_error(msg[0] ? msg : esp_err_to_name(err));
    } else if (do_install) {
        set_state("restarting");
        ESP_LOGI(TAG, "restarting into %s", m.version);
        cfg_flush();
        vTaskDelay(pdMS_TO_TICKS(1000)); // let the web UI fetch the state
        esp_restart();
    }
    portENTER_CRITICAL(&s_lock);
    s.state = "idle";
    s.installing = false;
    s.busy = false;
    portEXIT_CRITICAL(&s_lock);
    changed();
    vTaskDelete(NULL);
}

static esp_err_t start_job(bool do_install)
{
    portENTER_CRITICAL(&s_lock);
    bool busy = s.busy;
    s.busy = true;
    portEXIT_CRITICAL(&s_lock);
    if (busy) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xTaskCreate(job, "update", JOB_STACK, do_install ? (void *)1 : NULL, 4, NULL) != pdPASS) {
        portENTER_CRITICAL(&s_lock);
        s.busy = false;
        portEXIT_CRITICAL(&s_lock);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t update_check(void)
{
    return start_job(false);
}

esp_err_t update_install(void)
{
    return start_job(true);
}

static void on_timer(void *arg)
{
    (void)arg;
    net_status_t net;
    net_get_status(&net);
    int32_t mode = UPDATE_MODE_MANUAL;
    cfg_get_int("upd.mode", &mode);
    if (net.state != NET_CONNECTED || mode == UPDATE_MODE_MANUAL) {
        return;
    }
    int hour = -1;
    time_t now = time(NULL);
    if (now > 1600000000) {
        struct tm tm;
        localtime_r(&now, &tm);
        hour = tm.tm_hour;
    }
    portENTER_CRITICAL(&s_lock);
    int64_t last = s.last_check_s;
    bool available = s.available;
    portEXIT_CRITICAL(&s_lock);
    update_action_t a = update_plan((update_mode_t)mode, uptime_s(), last, hour, available,
                                    update_auto_allowed(running_version()));
    if (a != UPDATE_DO_NOTHING) {
        ESP_LOGI(TAG, "scheduled %s", a == UPDATE_DO_INSTALL ? "install" : "check");
        start_job(a == UPDATE_DO_INSTALL);
    }
}

void update_init(bool automatic)
{
    if (!automatic) {
        return;
    }
    static esp_timer_handle_t timer;
    const esp_timer_create_args_t args = {.callback = on_timer, .name = "update"};
    if (esp_timer_create(&args, &timer) == ESP_OK) {
        esp_timer_start_periodic(timer, (uint64_t)TIMER_PERIOD_S * 1000000);
    }
}

void update_on_change(void (*cb)(void))
{
    s_on_change = cb;
}

void update_get_status(update_status_t *out)
{
    memset(out, 0, sizeof(*out));
    strlcpy(out->running, running_version(), sizeof(out->running));
    out->auto_ok = update_auto_allowed(out->running);
    cfg_get_str("upd.repo", out->repo, sizeof(out->repo));
    portENTER_CRITICAL(&s_lock);
    out->state = s.state;
    strlcpy(out->latest, s.latest, sizeof(out->latest));
    out->installing = s.installing;
    out->available = s.available;
    out->checked = s.checked;
    out->done = s.done;
    out->total = s.total;
    strlcpy(out->error, s.error, sizeof(out->error));
    portEXIT_CRITICAL(&s_lock);
}
