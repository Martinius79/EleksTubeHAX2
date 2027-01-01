// SPDX-License-Identifier: GPL-3.0-or-later
// MQTT client for Home Assistant on the chips (Phase 6, D-028). One task does all publishing;
// the MQTT event handler and the settings listener only wake it. Commands are applied in the
// event handler through api_config_patch(), the same path as REST PATCH /api/config.

#include <stdlib.h>
#include <string.h>

#include "api.h"
#include "backlight.h"
#include "board.h"
#include "config.h"
#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mqtt_client.h"
#include "mqtt_ha.h"
#include "net.h"
#include "nvs.h"
#include "storage.h"
#include "update.h"

static const char *TAG = "mqtt_ha";

#define BIT_RESTART    (1u << 0) // mqtt.* changed: reconnect with the new settings
#define BIT_CONNECTED  (1u << 1) // announce: online, discovery, subscriptions, state
#define BIT_HA_ONLINE  (1u << 2) // Home Assistant restarted: discovery and state again
#define BIT_STATE      (1u << 3) // a setting changed: publish the state
#define STATE_EVERY_MS 60000     // also publish the state this often (RSSI, uptime)
#define WIFI_POLL_MS   250
#define STATE_DELAY_MS 300 // batch setting changes into one state message (P6.3)
#define MAX_FACES      32

static struct {
    TaskHandle_t task;
    esp_timer_handle_t state_timer, restart_timer;
    esp_mqtt_client_handle_t client;
    void (*faces)(void (*cb)(const char *name, void *ctx), void *ctx);
    bool (*is_night)(void);
    uint32_t faces_hash; // face list of the last discovery (resent when faces change)
    mqtt_ha_memory_t mem;
    char id[32], base[32], disc[32], status_topic[MQTT_HA_TOPIC_MAX];
    portMUX_TYPE lock;
    mqtt_ha_status_t st;
} s = {.mem = MQTT_HA_MEMORY_INIT, .lock = portMUX_INITIALIZER_UNLOCKED, .st = {.state = "off"}};

static void set_state(const char *state, const char *error)
{
    portENTER_CRITICAL(&s.lock);
    s.st.state = state;
    if (error) {
        strlcpy(s.st.error, error, sizeof(s.st.error));
    }
    portEXIT_CRITICAL(&s.lock);
}

static void wake(uint32_t bits)
{
    if (s.task) {
        xTaskNotify(s.task, bits, eSetBits);
    }
}

static void on_state_timer(void *arg)
{
    (void)arg;
    wake(BIT_STATE);
}

static void on_restart_timer(void *arg)
{
    (void)arg;
    wake(BIT_RESTART);
}

/** (Re)start `t`: several changes within the delay give one wake-up. */
static void delay_wake(esp_timer_handle_t t, uint32_t ms)
{
    esp_timer_stop(t); // fails harmlessly if not running
    esp_timer_start_once(t, (uint64_t)ms * 1000);
}

static void on_setting(const char *key, void *arg)
{
    (void)arg;
    if (strncmp(key, "mqtt.", 5) == 0) {
        delay_wake(s.restart_timer, 1000);
    } else {
        delay_wake(s.state_timer, STATE_DELAY_MS);
    }
}

static bool night_now(void)
{
    return s.is_night && s.is_night();
}

void mqtt_ha_publish_soon(void)
{
    if (s.state_timer) {
        delay_wake(s.state_timer, STATE_DELAY_MS);
    }
}

static void handle_data(esp_mqtt_event_handle_t e)
{
    const mqtt_ha_device_t dev = {.id = s.id, .disc = s.disc};
    if (e->current_data_offset == 0 && e->total_data_len > 0 &&
        mqtt_ha_v1_match(&dev, e->topic, (size_t)e->topic_len)) {
        char topic[MQTT_HA_TOPIC_MAX];
        if ((size_t)e->topic_len < sizeof(topic)) {
            memcpy(topic, e->topic, e->topic_len);
            topic[e->topic_len] = '\0';
            if (strcmp(topic, s.status_topic) == 0) {
                return; // mqtt.base "elekstubehax": that is our own status
            }
            ESP_LOGI(TAG, "clearing v1 topic %s", topic);
            esp_mqtt_client_enqueue(s.client, topic, "", 0, 1, 1, true);
        }
        return;
    }
    if (e->current_data_offset != 0 || e->data_len != e->total_data_len) {
        return; // commands are small; fragments are not ours
    }
    char ha_status[MQTT_HA_TOPIC_MAX];
    snprintf(ha_status, sizeof(ha_status), "%s/status", s.disc);
    if ((size_t)e->topic_len == strlen(ha_status) &&
        memcmp(e->topic, ha_status, e->topic_len) == 0) {
        if (e->data_len == 6 && memcmp(e->data, "online", 6) == 0) {
            wake(BIT_HA_ONLINE);
        }
        return;
    }
    char entity[24];
    if (!mqtt_ha_command_entity(s.base, s.id, e->topic, (size_t)e->topic_len, entity,
                                sizeof(entity))) {
        return;
    }
    switch (mqtt_ha_action(entity, e->data, (size_t)e->data_len)) {
        case MQTT_HA_RESTART:
            ESP_LOGI(TAG, "restart requested");
            api_schedule_reboot();
            return;
        case MQTT_HA_INSTALL: {
            esp_err_t err = update_install();
            ESP_LOGI(TAG, "firmware update requested: %s", esp_err_to_name(err));
            return;
        }
        case MQTT_HA_NO_ACTION:
            break;
    }
    char *patch = NULL;
    esp_err_t err =
        mqtt_ha_command(entity, e->data, (size_t)e->data_len, night_now(), &s.mem, &patch);
    char msg[96] = "";
    if (err == ESP_OK) {
        err = api_config_patch(patch, strlen(patch), msg, sizeof(msg));
    }
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "%s: %s", entity, patch);
        portENTER_CRITICAL(&s.lock);
        s.st.commands++;
        portEXIT_CRITICAL(&s.lock);
    } else {
        ESP_LOGW(TAG, "command %s '%.*s': %s", entity, e->data_len, e->data,
                 msg[0] ? msg : esp_err_to_name(err));
    }
    free(patch);
    // also after an error, so Home Assistant shows the real state again; through the same
    // delay as the settings listener, so a command gives one state message, not two
    delay_wake(s.state_timer, STATE_DELAY_MS);
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    esp_mqtt_event_handle_t e = data;
    switch ((esp_mqtt_event_id_t)id) {
        case MQTT_EVENT_CONNECTED:
            ESP_LOGI(TAG, "connected");
            set_state("connected", "");
            wake(BIT_CONNECTED);
            break;
        case MQTT_EVENT_DISCONNECTED:
            set_state("connecting", NULL);
            break;
        case MQTT_EVENT_ERROR:
            if (e->error_handle &&
                e->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
                set_state("error", "broker refused the connection (user / password?)");
            } else {
                set_state("connecting", "cannot reach the broker");
            }
            break;
        case MQTT_EVENT_DATA:
            handle_data(e);
            break;
        default:
            break;
    }
}

static void stop_client(void)
{
    if (s.client) {
        esp_mqtt_client_destroy(s.client);
        s.client = NULL;
    }
    set_state("off", NULL);
}

/** A first attempt without WiFi fails at once, and the client then pauses for 10 s. */
static void wait_for_wifi(void)
{
    net_status_t net;
    for (net_get_status(&net); net.state != NET_CONNECTED; net_get_status(&net)) {
        vTaskDelay(pdMS_TO_TICKS(WIFI_POLL_MS));
    }
}

static void start_client(void)
{
    wait_for_wifi(); // before reading the settings: they may change meanwhile
    bool on = false;
    cfg_get_bool("mqtt.on", &on);
    char setting[64] = "", url[MQTT_HA_URL_MAX], user[64] = "", pass[64] = "";
    cfg_get_str("mqtt.url", setting, sizeof(setting));
    mqtt_ha_broker_url(setting, url, sizeof(url)); // always fits
    if (!on || !url[0]) {
        set_state("off", "");
        return;
    }
    cfg_get_str("mqtt.user", user, sizeof(user));
    cfg_get_str("mqtt.pass", pass, sizeof(pass));
    cfg_get_str("mqtt.base", s.base, sizeof(s.base));
    cfg_get_str("mqtt.disc", s.disc, sizeof(s.disc));
    net_status_t net;
    net_get_status(&net);
    strlcpy(s.id, net.host, sizeof(s.id));
    snprintf(s.status_topic, sizeof(s.status_topic), "%s/%s/status", s.base, s.id);
    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = url,
        .broker.verification.crt_bundle_attach = esp_crt_bundle_attach, // for mqtts://
        .credentials.username = user[0] ? user : NULL,
        .credentials.client_id = s.id,
        .credentials.authentication.password = pass[0] ? pass : NULL,
        .session.last_will = {.topic = s.status_topic, .msg = "offline", .qos = 1, .retain = 1},
        .buffer.size = 2048,
        .buffer.out_size = 2048, // discovery messages with the face list
    };
    s.client = esp_mqtt_client_init(&cfg);
    if (!s.client) {
        set_state("error", "bad broker URL");
        return;
    }
    esp_mqtt_client_register_event(s.client, MQTT_EVENT_ANY, on_event, NULL);
    if (esp_mqtt_client_start(s.client) != ESP_OK) {
        stop_client();
        set_state("error", "cannot start the client");
        return;
    }
    set_state("connecting", "");
    const char *at = strrchr(url, '@'); // the log can be read remotely: no user:password@
    ESP_LOGI(TAG, "connecting to %s as %s", at ? at + 1 : url, s.id);
}

typedef struct {
    char *names[MAX_FACES];
    size_t n;
} faces_t;

static void add_face(const char *name, void *ctx)
{
    faces_t *f = ctx;
    if (f->n < MAX_FACES) {
        f->names[f->n] = strdup(name);
        if (f->names[f->n]) {
            f->n++;
        }
    }
}

typedef struct {
    uint32_t h;
    size_t n;
} face_hash_t;

/** FNV-1a over the first MAX_FACES names (as many as discovery sends) and their terminators. */
static void hash_face(const char *name, void *ctx)
{
    face_hash_t *f = ctx;
    if (f->n++ >= MAX_FACES) {
        return;
    }
    for (const char *p = name;; p++) {
        f->h = (f->h ^ (uint8_t)*p) * 16777619u;
        if (!*p) {
            break;
        }
    }
}

static uint32_t faces_hash(void)
{
    face_hash_t f = {.h = 2166136261u};
    if (s.faces) {
        s.faces(hash_face, &f);
    }
    return f.h;
}

// Development versions put the night mode on a device of its own and noted that as layout 2 in NVS:
// such a clock takes its entities back once (mqtt_ha_moved()).
#define NVS_NAMESPACE "mqtt_ha"
#define NVS_LAYOUT    "layout"

/** True once on a clock that noted the layout with the night mode device; clears the note. */
static bool take_back_night_mode(void)
{
    nvs_handle_t h;
    uint8_t v = 0;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    bool found = nvs_get_u8(h, NVS_LAYOUT, &v) == ESP_OK;
    if (found && nvs_erase_key(h, NVS_LAYOUT) == ESP_OK) {
        nvs_commit(h);
    }
    nvs_close(h);
    return found && v == 2;
}

/**
 * QoS 0 for all messages here: with QoS 1 the client keeps a copy of each until the broker confirms
 * it, about 20 KB at once. Nothing gets lost: a failed write ends the connection, and the next
 * CONNECTED event announces everything again.
 */
static void publish_discovery(void)
{
    if (!s.disc[0]) {
        return;
    }
    faces_t faces = {0};
    if (s.faces) {
        s.faces(add_face, &faces);
    }
    face_hash_t fh = {.h = 2166136261u};
    for (size_t i = 0; i < faces.n; i++) {
        hash_face(faces.names[i], &fh);
    }
    s.faces_hash = fh.h;
    char dev_name[64] = "", name[96];
    cfg_get_str("dev.name", dev_name, sizeof(dev_name));
    const board_profile_t *board = board_get_active();
    mqtt_ha_device_name(dev_name, board ? board->model : "EleksTubeHAX2", s.id, name, sizeof(name));
    mqtt_ha_device_t dev = {
        .id = s.id,
        .name = name,
        .vendor = board ? board->vendor : "EleksTubeHAX2",
        .model = board ? board->name : "EleksTubeHAX2",
        .version = esp_app_get_description()->version,
        .base = s.base,
        .disc = s.disc,
        .faces = (const char *const *)faces.names,
        .face_count = faces.n,
        .hwdim = board && board->dim.optional,
        .stripe = backlight_has_stripe(),
    };
    char topic[MQTT_HA_TOPIC_MAX];
    if (take_back_night_mode()) {
        for (size_t i = 0; i < mqtt_ha_entity_count(); i++) {
            char *payload = NULL;
            if (mqtt_ha_moved(i) &&
                mqtt_ha_discovery(&dev, i, topic, sizeof(topic), &payload) == ESP_OK) {
                esp_mqtt_client_publish(s.client, topic, "", 0, 0, 1);
            }
            free(payload);
        }
        vTaskDelay(pdMS_TO_TICKS(3000)); // Home Assistant removes them
    }
    for (size_t i = 0; i < mqtt_ha_entity_count(); i++) {
        char *payload = NULL;
        esp_err_t err = mqtt_ha_discovery(&dev, i, topic, sizeof(topic), &payload);
        if (err == ESP_OK) {
            esp_mqtt_client_publish(s.client, topic, payload, 0, 0, 1);
        } else if (err == ESP_ERR_NOT_SUPPORTED) {
            esp_mqtt_client_publish(s.client, topic, "", 0, 0, 1); // not on this board
        }
        free(payload);
    }
    for (size_t i = 0; i < faces.n; i++) {
        free(faces.names[i]);
    }
}

/** The broker sends what v1 left retained; handle_data() clears what belongs to this clock. */
static void subscribe_v1_topics(void)
{
    const mqtt_ha_device_t any = {.id = "+", .disc = s.disc};
    char topic[MQTT_HA_TOPIC_MAX];
    for (size_t i = 0; i < mqtt_ha_v1_topic_count(); i++) {
        if (mqtt_ha_v1_topic(&any, i, topic, sizeof(topic))) {
            esp_mqtt_client_subscribe(s.client, topic, 0);
        }
    }
}

static void publish_state(void)
{
    net_status_t net;
    net_get_status(&net);
    storage_info_t st;
    storage_get_info(&st);
    update_status_t up;
    update_get_status(&up);
    mqtt_ha_live_t live = {
        .rssi = net.rssi,
        .uptime = esp_timer_get_time() / 1000000,
        .night = night_now(),
        .ip = net.ip,
        .storage_free_kb = st.mounted ? (int64_t)(st.total - st.used) / 1024 : 0,
        .version = esp_app_get_description()->version,
        .latest = up.available ? up.latest : "", // only an installable release is offered
        .installing = up.installing,
        .progress = up.total ? (int)((uint64_t)up.done * 100 / up.total) : 0,
        .fw_error = up.error,
    };
    char *text = mqtt_ha_state_json(&live);
    if (text) {
        char topic[MQTT_HA_TOPIC_MAX];
        snprintf(topic, sizeof(topic), "%s/%s/state", s.base, s.id);
        esp_mqtt_client_publish(s.client, topic, text, 0, 0, 1);
        free(text);
    }
}

static void task(void *arg)
{
    (void)arg;
    start_client();
    for (;;) {
        uint32_t bits = 0;
        xTaskNotifyWait(0, UINT32_MAX, &bits, pdMS_TO_TICKS(STATE_EVERY_MS));
        if (bits & BIT_RESTART) {
            stop_client();
            start_client();
            continue; // the next CONNECTED event announces everything
        }
        portENTER_CRITICAL(&s.lock);
        bool connected = strcmp(s.st.state, "connected") == 0;
        portEXIT_CRITICAL(&s.lock);
        if (!s.client || !connected) {
            continue;
        }
        if (bits & BIT_CONNECTED) {
            esp_mqtt_client_publish(s.client, s.status_topic, "online", 0, 1, 1);
            char topic[MQTT_HA_TOPIC_MAX];
            snprintf(topic, sizeof(topic), "%s/%s/+/set", s.base, s.id);
            esp_mqtt_client_subscribe(s.client, topic, 1);
            if (s.disc[0]) {
                snprintf(topic, sizeof(topic), "%s/status", s.disc);
                esp_mqtt_client_subscribe(s.client, topic, 1);
            }
            subscribe_v1_topics(); // a clock moved from v1 keeps no dead v1 entities (D-031)
        }
        // after an upload or delete the face lists (select options, display effects) change
        if ((bits & (BIT_CONNECTED | BIT_HA_ONLINE)) ||
            (s.disc[0] && faces_hash() != s.faces_hash)) {
            publish_discovery();
        }
        publish_state(); // on every wake-up and every STATE_EVERY_MS
    }
}

esp_err_t mqtt_ha_start(void (*faces)(void (*cb)(const char *name, void *ctx), void *ctx),
                        bool (*is_night)(void))
{
    if (s.task) {
        return ESP_ERR_INVALID_STATE;
    }
    s.faces = faces;
    s.is_night = is_night;
    const esp_timer_create_args_t st = {.callback = on_state_timer, .name = "mqtt_state"};
    const esp_timer_create_args_t rt = {.callback = on_restart_timer, .name = "mqtt_restart"};
    esp_err_t err = esp_timer_create(&st, &s.state_timer);
    if (err == ESP_OK) {
        err = esp_timer_create(&rt, &s.restart_timer);
    }
    if (err == ESP_OK && xTaskCreate(task, "mqtt_ha", 6144, NULL, 3, &s.task) != pdPASS) {
        err = ESP_ERR_NO_MEM;
    }
    if (err == ESP_OK) {
        update_on_change(mqtt_ha_publish_soon); // progress and errors of an update
        err = cfg_subscribe(on_setting, NULL);
    }
    return err;
}

void mqtt_ha_get_status(mqtt_ha_status_t *out)
{
    portENTER_CRITICAL(&s.lock);
    *out = s.st;
    portEXIT_CRITICAL(&s.lock);
}
