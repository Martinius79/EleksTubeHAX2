// SPDX-License-Identifier: GPL-3.0-or-later
// HTTP server and the REST handlers (chips), see docs/API.md.

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "api.h"
#include "backlight.h"
#include "board.h"
#include "cJSON.h"
#include "config.h"
#include "display.h"
#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_core_dump.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "faces.h"
#include "faceview.h"
#include "factory.h"
#include "logbuf.h"
#include "lwip/sockets.h"
#include "mdns.h"
#include "net.h"
#include "ota.h"
#include "safemode.h"
#include "sdkconfig.h"
#include "storage.h"
#include "timekeeping.h"
#include "update.h"
#include "webui.h"

static const char *TAG = "api";

#define BODY_MAX     4096                           // JSON request bodies
#define FACE_MAX     (1024 * 1024)                  // largest face upload
#define UPLOAD_TMP   STORAGE_BASE "/api_upload.tmp" // own name: the console may upload too
#define FS_RESERVE   (8 * 1024) // kept free on the storage for LittleFS metadata
#define UPLOAD_CHUNK 2048
#define RECV_TRIES   6   // * 5 s (recv_wait_timeout)
#define REBOOT_DELAY 500 // ms, lets the answer leave first
#define FACES_PREFIX "/api/faces/"

static httpd_handle_t s_server;

// --- helpers ---------------------------------------------------------------------------------

static esp_err_t send_json(httpd_req_t *req, const char *status, cJSON *body)
{
    char *text = body ? cJSON_PrintUnformatted(body) : NULL;
    cJSON_Delete(body);
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, text ? text : "{}");
    free(text);
    return err;
}

static esp_err_t send_text_json(httpd_req_t *req, char *text)
{
    if (!text) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, text);
    free(text);
    return err;
}

static esp_err_t send_error(httpd_req_t *req, const char *status, const char *msg)
{
    cJSON *body = cJSON_CreateObject();
    cJSON_AddStringToObject(body, "error", msg);
    return send_json(req, status, body);
}

static esp_err_t send_ok_status(httpd_req_t *req, const char *status)
{
    cJSON *body = cJSON_CreateObject();
    cJSON_AddBoolToObject(body, "ok", true);
    return send_json(req, status, body);
}

static esp_err_t send_ok(httpd_req_t *req)
{
    return send_ok_status(req, "200 OK");
}

static const char *status_for(esp_err_t err)
{
    switch (err) {
        case ESP_ERR_NOT_FOUND:
            return "404 Not Found";
        case ESP_ERR_INVALID_ARG:
        case ESP_ERR_INVALID_SIZE:
        case ESP_ERR_INVALID_VERSION:
        case ESP_ERR_INVALID_CRC:
            return "400 Bad Request";
        case ESP_ERR_NO_MEM:
            return "507 Insufficient Storage";
        default:
            return "500 Internal Server Error";
    }
}

/** Password check (setting api.pass); sends 401 and returns false if it fails. */
static bool authorised(httpd_req_t *req)
{
    char pass[CFG_STR_MAX] = "";
    cfg_get_str("api.pass", pass, sizeof(pass));
    if (!pass[0]) {
        return true;
    }
    char header[2 * CFG_STR_MAX + 16] = "";
    bool ok = httpd_req_get_hdr_value_str(req, "Authorization", header, sizeof(header)) == ESP_OK &&
              api_auth_ok(header, pass);
    memset(pass, 0, sizeof(pass));
    if (!ok) {
        httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"EleksTubeHAX2\"");
        send_error(req, "401 Unauthorized", "password required");
    }
    return ok;
}

/**
 * httpd_req_recv() that gives up after RECV_TRIES timeouts in a row (<= 0: connection lost). The
 * server has one task: waiting for a client that vanished would block every other request.
 */
static int recv_some(httpd_req_t *req, char *buf, size_t len)
{
    int n = HTTPD_SOCK_ERR_TIMEOUT;
    for (int i = 0; i < RECV_TRIES && n == HTTPD_SOCK_ERR_TIMEOUT; i++) {
        n = httpd_req_recv(req, buf, len);
    }
    return n;
}

/** Read a JSON request body (at most BODY_MAX bytes) into a malloc'd, NUL-terminated buffer. */
static char *read_body(httpd_req_t *req)
{
    if (req->content_len == 0 || req->content_len > BODY_MAX) {
        send_error(req, "400 Bad Request", "body missing or too large");
        return NULL;
    }
    char *buf = malloc(req->content_len + 1);
    size_t got = 0;
    while (buf && got < req->content_len) {
        int n = recv_some(req, buf + got, req->content_len - got);
        if (n <= 0) {
            free(buf);
            return NULL; // connection lost, nothing to answer
        }
        got += (size_t)n;
    }
    if (!buf) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "out of memory");
        return NULL;
    }
    buf[got] = '\0';
    return buf;
}

// --- status and system -----------------------------------------------------------------------

static void add_time(cJSON *o)
{
    time_t now = time(NULL);
    struct tm lt;
    localtime_r(&now, &lt);
    char local[32];
    strftime(local, sizeof(local), "%Y-%m-%dT%H:%M:%S", &lt);
    cJSON *t = cJSON_AddObjectToObject(o, "time");
    cJSON_AddStringToObject(t, "local", local);
    cJSON_AddNumberToObject(t, "utc", (double)now);
    cJSON_AddStringToObject(t, "source", tk_source_name(tk_source()));
}

static void add_wifi(cJSON *o)
{
    net_status_t st;
    net_get_status(&st);
    cJSON *w = cJSON_AddObjectToObject(o, "wifi");
    cJSON_AddStringToObject(w, "state", net_state_name(st.state));
    cJSON_AddStringToObject(w, "ssid", st.ssid);
    cJSON_AddStringToObject(w, "ip", st.ip);
    cJSON_AddStringToObject(w, "host", st.host);
    cJSON_AddNumberToObject(w, "rssi", st.rssi);
    cJSON_AddNumberToObject(w, "retries", st.retries);
    cJSON_AddNumberToObject(w, "reason", st.reason);
    cJSON_AddNumberToObject(w, "disconnects", st.disconnects);
    cJSON_AddBoolToObject(w, "ap", st.ap);
    cJSON_AddStringToObject(w, "ap_ssid", st.ap_ssid);
    cJSON_AddNumberToObject(w, "ap_clients", st.ap_clients);
}

static esp_err_t get_status(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    cJSON *o = cJSON_CreateObject();
    char name[CFG_STR_MAX] = "", face[CFG_STR_MAX];
    cfg_get_str("dev.name", name, sizeof(name));
    faceview_face_name(face, sizeof(face));
    const board_profile_t *board = board_get_active();
    cJSON_AddStringToObject(o, "name", name[0] || !board ? name : board->name);
    cJSON_AddStringToObject(o, "version", esp_app_get_description()->version);
    cJSON_AddStringToObject(o, "board", board ? board->id : "");
    cJSON_AddStringToObject(o, "face", face);
    cJSON_AddNumberToObject(o, "uptime", (double)(esp_timer_get_time() / 1000000));
    if (safemode_active()) {
        cJSON *sm = cJSON_AddObjectToObject(o, "safe_mode");
        cJSON_AddNumberToObject(sm, "crashes", safemode_crashes());
    }
    if (display_width()) {
        cJSON *d = cJSON_AddObjectToObject(o, "display");
        cJSON_AddNumberToObject(d, "width", display_width());
        cJSON_AddNumberToObject(d, "height", display_height());
        // the panels can be dimmed by PWM
        cJSON_AddBoolToObject(d, "hwdim",
                              board && (board->dim.mode == BOARD_DIM_PWM ||
                                        board->dim.mode == BOARD_DIM_I2C_EXPANDER));
        // the setting disp.hwdim only means something where the part for it may be missing
        cJSON_AddBoolToObject(d, "hwdim_setting", board && board->dim.optional);
    }
    // an LED stripe below the tubes has its own effect (led2.*)
    cJSON_AddBoolToObject(cJSON_AddObjectToObject(o, "backlight"), "stripe",
                          backlight_has_stripe());
    add_time(o);
    add_wifi(o);
    return send_json(req, "200 OK", o);
}

/** Summary of a stored core dump (P5.7) as "coredump": {...}; nothing if there is none. */
static void add_coredump(cJSON *o)
{
    size_t addr = 0, size = 0;
    if (esp_core_dump_image_get(&addr, &size) != ESP_OK) {
        return;
    }
    cJSON *c = cJSON_AddObjectToObject(o, "coredump");
    cJSON_AddNumberToObject(c, "size", (double)size);
    char text[16 * 11 + 1];
    if (esp_core_dump_get_panic_reason(text, sizeof(text)) == ESP_OK) {
        cJSON_AddStringToObject(c, "reason", text);
    }
    esp_core_dump_summary_t *sum = malloc(sizeof(*sum));
    if (sum && esp_core_dump_get_summary(sum) == ESP_OK) {
        cJSON_AddStringToObject(c, "task", sum->exc_task);
        snprintf(text, sizeof(text), "0x%08" PRIx32, sum->exc_pc);
        cJSON_AddStringToObject(c, "pc", text);
        size_t n = 0;
        text[0] = '\0';
#if CONFIG_IDF_TARGET_ARCH_XTENSA // RISC-V summaries hold a stack dump, no backtrace
        for (uint32_t i = 0; i < sum->exc_bt_info.depth && i < 16; i++) {
            n += snprintf(text + n, sizeof(text) - n, "%s0x%08" PRIx32, i ? " " : "",
                          sum->exc_bt_info.bt[i]);
        }
#endif
        (void)n;
        cJSON_AddStringToObject(c, "backtrace", text);
        snprintf(text, sizeof(text), "%.16s", (const char *)sum->app_elf_sha256);
        cJSON_AddStringToObject(c, "elf_sha256", text);
    }
    free(sum);
}

/** GET /api/system/coredump: the stored core dump as it is in flash ("raw" format). */
static esp_err_t get_coredump(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    size_t addr = 0, size = 0;
    const esp_partition_t *part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, NULL);
    if (!part || esp_core_dump_image_get(&addr, &size) != ESP_OK || addr < part->address) {
        return send_error(req, "404 Not Found", "no core dump stored");
    }
    char *buf = malloc(UPLOAD_CHUNK);
    if (!buf) {
        return send_error(req, "500 Internal Server Error", "out of memory");
    }
    char disposition[80];
    snprintf(disposition, sizeof(disposition), "attachment; filename=\"coredump-%s.bin\"",
             esp_app_get_description()->version);
    httpd_resp_set_type(req, "application/octet-stream");
    httpd_resp_set_hdr(req, "Content-Disposition", disposition);
    esp_err_t err = ESP_OK;
    for (size_t done = 0; err == ESP_OK && done < size;) {
        size_t n = size - done < UPLOAD_CHUNK ? size - done : UPLOAD_CHUNK;
        err = esp_partition_read(part, addr - part->address + done, buf, n);
        if (err == ESP_OK) {
            err = httpd_resp_send_chunk(req, buf, (ssize_t)n);
        }
        done += n;
    }
    free(buf);
    if (err != ESP_OK) {
        return ESP_FAIL; // headers are out: close the connection
    }
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t delete_coredump(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    esp_err_t err = esp_core_dump_image_erase();
    return err == ESP_OK ? send_ok(req) : send_error(req, status_for(err), "cannot erase");
}

/** GET /api/log: the last log lines as text, across restarts (P5.10). */
static esp_err_t get_log(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char buf[512];
    uint32_t pos = 0;
    // bounded: lines written meanwhile must not keep this going
    for (size_t sent = 0, n; sent < LOGBUF_SIZE; sent += n) {
        n = logbuf_read(&pos, buf, sizeof(buf));
        if (n == 0) {
            break;
        }
        if (httpd_resp_send_chunk(req, buf, (ssize_t)n) != ESP_OK) {
            return ESP_FAIL;
        }
    }
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t get_system(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    const esp_app_desc_t *app = esp_app_get_description();
    const board_profile_t *board = board_get_active();
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "version", app->version);
    cJSON_AddStringToObject(o, "idf", app->idf_ver);
    cJSON_AddStringToObject(o, "built", app->date);
    cJSON_AddStringToObject(o, "variant", CONFIG_APP_VARIANT);
    cJSON_AddStringToObject(o, "chip", board ? board_chip_name(board->chip) : "");
    cJSON_AddStringToObject(o, "board", board ? board->id : "");
    cJSON_AddStringToObject(o, "board_name", board ? board->name : "");
    cJSON_AddNumberToObject(o, "uptime", (double)(esp_timer_get_time() / 1000000));
    cJSON_AddNumberToObject(o, "reset_reason", esp_reset_reason());
    cJSON *heap = cJSON_AddObjectToObject(o, "heap");
    cJSON_AddNumberToObject(heap, "free",
                            heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    cJSON_AddNumberToObject(heap, "minimum",
                            heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    cJSON_AddNumberToObject(
        heap, "largest", heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    size_t psram = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    if (psram) {
        cJSON *p = cJSON_AddObjectToObject(o, "psram");
        cJSON_AddNumberToObject(p, "total", psram);
        cJSON_AddNumberToObject(p, "free", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    }
    add_coredump(o);
    return send_json(req, "200 OK", o);
}

static void reboot_now(void *arg)
{
    cfg_flush();
    esp_restart();
}

esp_err_t api_schedule_reboot(void)
{
    static esp_timer_handle_t timer;
    const esp_timer_create_args_t args = {.callback = reboot_now, .name = "api_reboot"};
    if (!timer) {
        ESP_RETURN_ON_ERROR(esp_timer_create(&args, &timer), TAG, "timer");
    }
    esp_timer_stop(timer); // fails harmlessly if not running
    return esp_timer_start_once(timer, REBOOT_DELAY * 1000);
}

static esp_err_t post_reboot(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    char query[32], safe[4] = "";
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        httpd_query_key_value(query, "safe", safe, sizeof(safe));
    }
    if (strcmp(safe, "1") == 0) {
        safemode_request(); // next start without displays (P5.3)
    }
    if (api_schedule_reboot() != ESP_OK) {
        return send_error(req, "500 Internal Server Error", "no timer");
    }
    ESP_LOGI(TAG, "reboot requested");
    return send_ok(req);
}

/** POST /api/system/factory-reset {"confirm": true, "faces": false}: defaults, then restart. */
static esp_err_t post_factory_reset(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    char *body = read_body(req);
    if (!body) {
        return ESP_OK;
    }
    cJSON *o = cJSON_Parse(body);
    free(body);
    bool confirmed = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "confirm"));
    bool faces = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "faces"));
    cJSON_Delete(o);
    if (!confirmed) {
        return send_error(req, "400 Bad Request", "send {\"confirm\": true} to reset all settings");
    }
    esp_err_t err = factory_reset(faces);
    if (err == ESP_OK) {
        err = api_schedule_reboot();
    }
    if (err != ESP_OK) {
        return send_error(req, status_for(err), "factory reset failed");
    }
    return send_ok(req);
}

// --- board profile -----------------------------------------------------------------------------

/** GET /api/boards: profiles for this chip, the active and the stored one. */
static esp_err_t get_boards(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    const board_profile_t *active = board_get_active();
    char stored[BOARD_ID_MAX_LEN] = "";
    board_load_id(stored, sizeof(stored));
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "active", active ? active->id : "");
    cJSON_AddStringToObject(o, "stored", stored);
    cJSON_AddBoolToObject(o, "safe_mode", safemode_active());
    cJSON *list = cJSON_AddArrayToObject(o, "boards");
    for (size_t i = 0; i < board_profile_count(); i++) {
        const board_profile_t *b = board_profile_at(i);
        if (b->chip != board_current_chip()) {
            continue;
        }
        cJSON *e = cJSON_CreateObject();
        cJSON_AddStringToObject(e, "id", b->id);
        cJSON_AddStringToObject(e, "name", b->name);
        cJSON_AddItemToArray(list, e);
    }
    return send_json(req, "200 OK", o);
}

/** PUT /api/board {"id": "..."}: store the profile; it applies after a restart. */
static esp_err_t put_board(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    char *body = read_body(req);
    if (!body) {
        return ESP_OK;
    }
    cJSON *o = cJSON_Parse(body);
    free(body);
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(o, "id");
    esp_err_t err = cJSON_IsString(id) ? board_save_id(id->valuestring) : ESP_ERR_INVALID_ARG;
    cJSON_Delete(o);
    if (err != ESP_OK) {
        bool bad_id =
            err == ESP_ERR_NOT_FOUND || err == ESP_ERR_NOT_SUPPORTED || err == ESP_ERR_INVALID_ARG;
        return send_error(req, bad_id ? "400 Bad Request" : status_for(err),
                          "unknown board profile for this chip");
    }
    return send_ok(req);
}

// --- firmware update -------------------------------------------------------------------------

static esp_err_t get_ota(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    ota_status_t st;
    ota_get_status(&st);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "running", st.running);
    cJSON_AddStringToObject(o, "variant", CONFIG_APP_VARIANT);
    cJSON_AddStringToObject(o, "version", st.version);
    cJSON_AddStringToObject(o, "state", st.state);
    cJSON_AddStringToObject(o, "other", st.other);
    cJSON_AddStringToObject(o, "other_version", st.other_version);
    cJSON_AddBoolToObject(o, "rollback_possible", st.rollback_possible);
    cJSON_AddBoolToObject(o, "rollback_supported", st.rollback_supported);
    cJSON_AddBoolToObject(o, "busy", st.busy);
    return send_json(req, "200 OK", o);
}

/** POST /api/ota: the body is the app image (<project>.bin of the same variant). */
static esp_err_t post_ota(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    char msg[96] = "";
    esp_err_t err = req->content_len ? ota_begin(req->content_len) : ESP_ERR_INVALID_SIZE;
    if (err != ESP_OK) {
        return send_error(req, err == ESP_ERR_INVALID_STATE ? "409 Conflict" : status_for(err),
                          err == ESP_ERR_INVALID_STATE ? "an update is already running"
                                                       : "missing or too large image");
    }
    char *buf = malloc(UPLOAD_CHUNK);
    size_t got = 0;
    err = buf ? ESP_OK : ESP_ERR_NO_MEM;
    int64_t t0 = esp_timer_get_time();
    while (err == ESP_OK && got < req->content_len) {
        size_t want = req->content_len - got;
        int n = recv_some(req, buf, want < UPLOAD_CHUNK ? want : UPLOAD_CHUNK);
        if (n <= 0) {
            err = ESP_ERR_TIMEOUT;
            break;
        }
        got += (size_t)n;
        err = ota_write(buf, (size_t)n, msg, sizeof(msg));
    }
    free(buf);
    if (err != ESP_OK) {
        ota_abort();
        if (err == ESP_ERR_TIMEOUT) {
            return ESP_FAIL; // connection lost: close it
        }
        return send_error(req, status_for(err), msg[0] ? msg : esp_err_to_name(err));
    }
    char version[33];
    err = ota_finish(version, sizeof(version), msg, sizeof(msg));
    if (err != ESP_OK) {
        return send_error(req, "400 Bad Request", msg);
    }
    ESP_LOGI(TAG, "firmware %s received in %lld ms, restarting", version,
             (long long)((esp_timer_get_time() - t0) / 1000));
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", true);
    cJSON_AddStringToObject(o, "version", version);
    cJSON_AddBoolToObject(o, "restarting", true);
    err = send_json(req, "200 OK", o);
    api_schedule_reboot();
    return err;
}

// --- release update (P5.2) -------------------------------------------------------------------

static esp_err_t get_update(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    update_status_t st;
    update_get_status(&st);
    int32_t mode = 0;
    cfg_get_int("upd.mode", &mode);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "state", st.state);
    cJSON_AddStringToObject(o, "running", st.running);
    cJSON_AddStringToObject(o, "variant", CONFIG_APP_VARIANT);
    cJSON_AddStringToObject(o, "latest", st.latest);
    cJSON_AddBoolToObject(o, "available", st.available);
    cJSON_AddBoolToObject(o, "auto_ok", st.auto_ok);
    cJSON_AddNumberToObject(o, "mode", mode);
    cJSON_AddStringToObject(o, "repo", st.repo);
    cJSON_AddNumberToObject(o, "checked", (double)st.checked);
    cJSON_AddNumberToObject(o, "done", st.done);
    cJSON_AddNumberToObject(o, "total", st.total);
    cJSON_AddStringToObject(o, "error", st.error);
    return send_json(req, "200 OK", o);
}

static esp_err_t start_update_job(httpd_req_t *req, esp_err_t (*start)(void))
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    esp_err_t err = start();
    if (err == ESP_ERR_INVALID_STATE) {
        return send_error(req, "409 Conflict", "an update check or install is running");
    }
    if (err != ESP_OK) {
        return send_error(req, "500 Internal Server Error", esp_err_to_name(err));
    }
    return send_ok_status(req, "202 Accepted");
}

static esp_err_t post_update_check(httpd_req_t *req)
{
    return start_update_job(req, update_check);
}

static esp_err_t post_update_install(httpd_req_t *req)
{
    return start_update_job(req, update_install);
}

// --- config ----------------------------------------------------------------------------------

static esp_err_t get_config(httpd_req_t *req)
{
    return authorised(req) ? send_text_json(req, api_config_json()) : ESP_OK;
}

static esp_err_t get_schema(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char buf[1024]; // collects entries, so not every one becomes a packet
    size_t fill = 0;
    esp_err_t err = ESP_OK;
    for (size_t i = 0; err == ESP_OK && i < cfg_item_count(); i++) {
        char *item = api_config_schema_item(i);
        if (!item) {
            return ESP_FAIL; // headers may be out: close the connection
        }
        size_t len = strlen(item);
        if (fill + len + 2 > sizeof(buf)) { // separator and closing bracket
            err = fill ? httpd_resp_send_chunk(req, buf, (ssize_t)fill) : ESP_OK;
            fill = 0;
        }
        buf[fill++] = i ? ',' : '[';
        if (fill + len + 1 <= sizeof(buf)) {
            memcpy(buf + fill, item, len);
            fill += len;
        } else if (err == ESP_OK) { // longer than the buffer
            err = httpd_resp_send_chunk(req, buf, (ssize_t)fill);
            fill = 0;
            if (err == ESP_OK) {
                err = httpd_resp_send_chunk(req, item, (ssize_t)len);
            }
        }
        free(item);
    }
    if (err == ESP_OK) {
        buf[fill++] = ']';
        err = httpd_resp_send_chunk(req, buf, (ssize_t)fill);
    }
    return err == ESP_OK ? httpd_resp_send_chunk(req, NULL, 0) : ESP_FAIL;
}

static esp_err_t patch_config(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    char *body = read_body(req);
    if (!body) {
        return ESP_OK;
    }
    char msg[96];
    esp_err_t err = api_config_patch(body, strlen(body), msg, sizeof(msg));
    free(body);
    if (err != ESP_OK) {
        return send_error(req, status_for(err), msg);
    }
    return send_text_json(req, api_config_json());
}

// --- time zones ------------------------------------------------------------------------------

/** GET /api/timezones: {"version": "...", "zones": [...]} (sent in chunks, ~8 KB). */
static esp_err_t get_timezones(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "max-age=86400");
    char buf[512];
    int n = snprintf(buf, sizeof(buf), "{\"version\":\"%s\",\"zones\":[", tz_version());
    for (size_t i = 0; i < tz_count(); i++) {
        const char *z = tz_name_at(i);
        if (n + strlen(z) + 4 > sizeof(buf)) {
            if (httpd_resp_send_chunk(req, buf, n) != ESP_OK) {
                return ESP_FAIL;
            }
            n = 0;
        }
        n += snprintf(buf + n, sizeof(buf) - n, "%s\"%s\"", i ? "," : "", z);
    }
    n += snprintf(buf + n, sizeof(buf) - n, "]}");
    if (httpd_resp_send_chunk(req, buf, n) != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send_chunk(req, NULL, 0);
}

// --- faces -----------------------------------------------------------------------------------

static void add_face(const char *name, void *ctx)
{
    cJSON_AddItemToArray(ctx, cJSON_CreateString(name));
}

static esp_err_t get_faces(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    char active[CFG_STR_MAX], setting[CFG_STR_MAX] = "";
    faceview_face_name(active, sizeof(active));
    cfg_get_str("clock.face", setting, sizeof(setting));
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "active", active);
    cJSON_AddStringToObject(o, "setting", setting);
    faceview_list(add_face, cJSON_AddArrayToObject(o, "faces"));
    storage_info_t st;
    storage_get_info(&st);
    cJSON *j = cJSON_AddObjectToObject(o, "storage");
    cJSON_AddBoolToObject(j, "mounted", st.mounted);
    cJSON_AddNumberToObject(j, "total", (double)st.total);
    cJSON_AddNumberToObject(j, "used", (double)st.used);
    return send_json(req, "200 OK", o);
}

/** Bytes an upload may use: free space minus a reserve for the file system itself. */
static size_t upload_room(void)
{
    storage_info_t st;
    storage_get_info(&st);
    size_t free_bytes = st.total > st.used ? st.total - st.used : 0;
    return free_bytes > FS_RESERVE ? free_bytes - FS_RESERVE : 0;
}

/** Face name from the URI /api/faces/<name> (no query string); false if missing or too long. */
static bool face_name(httpd_req_t *req, char *out, size_t size)
{
    const char *p = req->uri + strlen(FACES_PREFIX);
    size_t n = strcspn(p, "?");
    if (n == 0 || n >= size) {
        send_error(req, "400 Bad Request", "face name missing or too long");
        return false;
    }
    memcpy(out, p, n);
    out[n] = '\0';
    return true;
}

/** PUT /api/faces/<name>: the body is the .etf file (application/octet-stream). */
static esp_err_t put_face(httpd_req_t *req)
{
    char name[CFG_STR_MAX];
    if (!authorised(req) || !face_name(req, name, sizeof(name))) {
        return ESP_OK;
    }
    if (req->content_len == 0 || req->content_len > FACE_MAX) {
        return send_error(req, "400 Bad Request", "file missing or too large");
    }
    storage_info_t st;
    storage_get_info(&st);
    if (!st.mounted) {
        return send_error(req, "503 Service Unavailable", "storage not available - format it");
    }
    if (req->content_len > upload_room()) {
        char msg[64];
        snprintf(msg, sizeof(msg), "not enough space (%u KB free)",
                 (unsigned)(upload_room() / 1024));
        return send_error(req, "507 Insufficient Storage", msg);
    }
    char *buf = malloc(UPLOAD_CHUNK);
    FILE *f = buf ? fopen(UPLOAD_TMP, "wb") : NULL;
    esp_err_t err = !buf ? ESP_ERR_NO_MEM : !f ? ESP_FAIL : ESP_OK;
    size_t got = 0;
    while (err == ESP_OK && got < req->content_len) {
        size_t want = req->content_len - got;
        int n = recv_some(req, buf, want < UPLOAD_CHUNK ? want : UPLOAD_CHUNK);
        if (n <= 0) {
            err = ESP_ERR_TIMEOUT;
        } else if (fwrite(buf, 1, (size_t)n, f) != (size_t)n) {
            err = ESP_ERR_NO_MEM; // storage full
        }
        got += n > 0 ? (size_t)n : 0;
    }
    if (f && fclose(f) != 0 && err == ESP_OK) {
        err = ESP_ERR_NO_MEM;
    }
    free(buf);
    if (err != ESP_OK) {
        unlink(UPLOAD_TMP);
        if (err == ESP_ERR_TIMEOUT) {
            return ESP_FAIL; // connection lost: close it
        }
        return send_error(req, status_for(err), "upload failed");
    }
    err = faceview_install(UPLOAD_TMP, name);
    if (err != ESP_OK) {
        return send_error(req, status_for(err), "not a valid face for this clock");
    }
    ESP_LOGI(TAG, "face %s uploaded (%u bytes)", name, (unsigned)got);
    return send_ok_status(req, "201 Created");
}

static esp_err_t delete_face(httpd_req_t *req)
{
    char name[CFG_STR_MAX];
    if (!authorised(req) || !face_name(req, name, sizeof(name))) {
        return ESP_OK;
    }
    if (strcmp(name, FACES_BUILTIN_NAME) == 0) {
        return send_error(req, "400 Bad Request", "the embedded face cannot be deleted");
    }
    esp_err_t err = faceview_remove(name);
    return err == ESP_OK ? send_ok(req) : send_error(req, status_for(err), "cannot delete");
}

/** POST /api/storage/format {"confirm": true}: erase all stored faces. */
static esp_err_t post_format(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    char *body = read_body(req);
    if (!body) {
        return ESP_OK;
    }
    cJSON *o = cJSON_Parse(body);
    free(body);
    bool confirmed = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "confirm"));
    cJSON_Delete(o);
    if (!confirmed) {
        return send_error(req, "400 Bad Request", "send {\"confirm\": true} to erase all faces");
    }
    esp_err_t err = faceview_with_files_closed(storage_format);
    if (err != ESP_OK) {
        return send_error(req, status_for(err), "format failed");
    }
    ESP_LOGW(TAG, "storage formatted");
    return send_ok(req);
}

// --- wifi ------------------------------------------------------------------------------------

static esp_err_t get_wifi(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    cJSON *o = cJSON_CreateObject();
    add_wifi(o);
    cJSON *w = cJSON_DetachItemFromObject(o, "wifi");
    cJSON_Delete(o);
    return send_json(req, "200 OK", w);
}

static void add_network(const char *ssid, int8_t rssi, bool open, void *ctx)
{
    cJSON *n = cJSON_CreateObject();
    cJSON_AddStringToObject(n, "ssid", ssid);
    cJSON_AddNumberToObject(n, "rssi", rssi);
    cJSON_AddBoolToObject(n, "open", open);
    cJSON_AddItemToArray(ctx, n);
}

static esp_err_t get_scan(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    cJSON *list = cJSON_CreateArray();
    esp_err_t err = net_scan(add_network, list);
    if (err != ESP_OK) {
        cJSON_Delete(list);
        return send_error(req, "503 Service Unavailable", esp_err_to_name(err));
    }
    return send_json(req, "200 OK", list);
}

/** POST /api/wifi {"ssid": "...", "password": "..."}: store and connect. */
static esp_err_t post_wifi(httpd_req_t *req)
{
    if (!authorised(req)) {
        return ESP_OK;
    }
    char *body = read_body(req);
    if (!body) {
        return ESP_OK;
    }
    cJSON *o = cJSON_Parse(body);
    free(body);
    const cJSON *ssid = cJSON_GetObjectItemCaseSensitive(o, "ssid");
    const cJSON *pass = cJSON_GetObjectItemCaseSensitive(o, "password");
    esp_err_t err = cJSON_IsString(ssid) && ssid->valuestring[0] && (!pass || cJSON_IsString(pass))
                        ? ESP_OK
                        : ESP_ERR_INVALID_ARG;
    if (err == ESP_OK) {
        err = cfg_set_str("wifi.pass", pass ? pass->valuestring : "");
    }
    if (err == ESP_OK) {
        err = cfg_set_str("wifi.ssid", ssid->valuestring); // the SSID change reconnects
    }
    if (err == ESP_OK) {
        err = cfg_set_bool("wifi.on", true);
    }
    cJSON_Delete(o);
    if (err != ESP_OK) {
        return send_error(req, status_for(err), "expected ssid (1-32) and password (0-63)");
    }
    return send_ok(req);
}

// --- web UI ----------------------------------------------------------------------------------

/**
 * GET of every path outside /api: the single-page web UI (gzip, revalidated via ETag = build).
 * Unknown /api paths get a JSON 404 instead.
 */
/** True if the request came in over the setup network (local address = NET_AP_IP). */
static bool via_setup_network(httpd_req_t *req)
{
    struct sockaddr_storage local;
    socklen_t len = sizeof(local);
    if (getsockname(httpd_req_to_sockfd(req), (struct sockaddr *)&local, &len) != 0 ||
        local.ss_family != AF_INET) {
        return false;
    }
    struct in_addr ap;
    inet_aton(NET_AP_IP, &ap);
    return ((struct sockaddr_in *)&local)->sin_addr.s_addr == ap.s_addr;
}

static esp_err_t get_page(httpd_req_t *req)
{
    if (strncmp(req->uri, "/api/", 5) == 0 || strcmp(req->uri, "/api") == 0) {
        return send_error(req, "404 Not Found", "no such endpoint");
    }
    char host[64] = "";
    httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host));
    if (strcmp(host, NET_AP_IP) != 0 && via_setup_network(req)) {
        // captive portal: phones probe some well-known page; send them to the WiFi setup
        httpd_resp_set_status(req, "302 Found");
        httpd_resp_set_hdr(req, "Location", "http://" NET_AP_IP "/#/wifi");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        return httpd_resp_send(req, NULL, 0);
    }
    char etag[24], match[24] = "";
    char sha[9];
    esp_app_get_elf_sha256(sha, sizeof(sha));
    snprintf(etag, sizeof(etag), "\"%s\"", sha);
    httpd_resp_set_hdr(req, "ETag", etag);
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    if (httpd_req_get_hdr_value_str(req, "If-None-Match", match, sizeof(match)) == ESP_OK &&
        strcmp(match, etag) == 0) {
        httpd_resp_set_status(req, "304 Not Modified");
        return httpd_resp_send(req, NULL, 0);
    }
    size_t size;
    const uint8_t *page = webui_page(&size);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    return httpd_resp_send(req, (const char *)page, (ssize_t)size);
}

// --- server ----------------------------------------------------------------------------------

static const httpd_uri_t ROUTES[] = {
    {.uri = "/api/status", .method = HTTP_GET, .handler = get_status},
    {.uri = "/api/system", .method = HTTP_GET, .handler = get_system},
    {.uri = "/api/log", .method = HTTP_GET, .handler = get_log},
    {.uri = "/api/system/reboot", .method = HTTP_POST, .handler = post_reboot},
    {.uri = "/api/system/factory-reset", .method = HTTP_POST, .handler = post_factory_reset},
    {.uri = "/api/boards", .method = HTTP_GET, .handler = get_boards},
    {.uri = "/api/system/coredump", .method = HTTP_GET, .handler = get_coredump},
    {.uri = "/api/system/coredump", .method = HTTP_DELETE, .handler = delete_coredump},
    {.uri = "/api/board", .method = HTTP_PUT, .handler = put_board},
    {.uri = "/api/ota", .method = HTTP_GET, .handler = get_ota},
    {.uri = "/api/ota", .method = HTTP_POST, .handler = post_ota},
    {.uri = "/api/update", .method = HTTP_GET, .handler = get_update},
    {.uri = "/api/update/check", .method = HTTP_POST, .handler = post_update_check},
    {.uri = "/api/update/install", .method = HTTP_POST, .handler = post_update_install},
    {.uri = "/api/config", .method = HTTP_GET, .handler = get_config},
    {.uri = "/api/config", .method = HTTP_PATCH, .handler = patch_config},
    {.uri = "/api/config/schema", .method = HTTP_GET, .handler = get_schema},
    {.uri = "/api/faces", .method = HTTP_GET, .handler = get_faces},
    {.uri = "/api/timezones", .method = HTTP_GET, .handler = get_timezones},
    {.uri = FACES_PREFIX "*", .method = HTTP_PUT, .handler = put_face},
    {.uri = FACES_PREFIX "*", .method = HTTP_DELETE, .handler = delete_face},
    {.uri = "/api/storage/format", .method = HTTP_POST, .handler = post_format},
    {.uri = "/api/wifi", .method = HTTP_GET, .handler = get_wifi},
    {.uri = "/api/wifi", .method = HTTP_POST, .handler = post_wifi},
    {.uri = "/api/wifi/scan", .method = HTTP_GET, .handler = get_scan},
    {.uri = "/*", .method = HTTP_GET, .handler = get_page}, // last: catches everything else
};

esp_err_t api_start(void)
{
    if (s_server) {
        return ESP_OK;
    }
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = API_PORT;
    cfg.stack_size = 8192; // cJSON and file access
    cfg.max_uri_handlers = sizeof(ROUTES) / sizeof(ROUTES[0]) + 4;
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.lru_purge_enable = true;
    // drop connections whose client went away without a word (WiFi lost): 30 s idle + 3 * 10 s
    cfg.keep_alive_enable = true;
    cfg.keep_alive_idle = 30;
    cfg.keep_alive_interval = 10;
    cfg.keep_alive_count = 3;
    ESP_RETURN_ON_ERROR(httpd_start(&s_server, &cfg), TAG, "start");
    for (size_t i = 0; i < sizeof(ROUTES) / sizeof(ROUTES[0]); i++) {
        ESP_RETURN_ON_ERROR(httpd_register_uri_handler(s_server, &ROUTES[i]), TAG, "route %s",
                            ROUTES[i].uri);
    }
    // announce the web interface (needs mdns_init() from net_start())
    mdns_txt_item_t txt[] = {
        {"version", esp_app_get_description()->version},
        {"path", "/"},
        {"api", "/api"},
    };
    esp_err_t err = mdns_service_add(NULL, "_http", "_tcp", API_PORT, txt, 3);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "mDNS service: %s", esp_err_to_name(err));
    }
    ESP_LOGI(TAG, "REST API on port %d", API_PORT);
    return ESP_OK;
}
