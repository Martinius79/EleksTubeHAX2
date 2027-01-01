// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for MQTT / Home Assistant (components/mqtt_ha/mqtt_ha_logic.c).

#include <stdlib.h>
#include <string.h>

#include "api.h"
#include "cJSON.h"
#include "config.h"
#include "mqtt_ha.h"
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

static const char *const FACES[] = {"minimal", "nixie-glow"};
static const mqtt_ha_device_t DEV = {
    .id = "ipstube-a1b2c3",
    .name = "Kitchen clock",
    .vendor = "IPSTube",
    .model = "IPSTube H401/H402 (Gen1, ESP32)",
    .version = "v0.3.0",
    .base = "elekstubehax2",
    .disc = "homeassistant",
    .faces = FACES,
    .face_count = 2,
    .hwdim = true,
    .stripe = true,
};

/** Index of entity `key` (its discovery topic ends in "/<key>/config"). */
static size_t entity_index(const char *key)
{
    char topic[MQTT_HA_TOPIC_MAX], tail[48];
    snprintf(tail, sizeof(tail), "/%s/config", key);
    for (size_t i = 0; i < mqtt_ha_entity_count(); i++) {
        char *payload = NULL;
        mqtt_ha_discovery(&DEV, i, topic, sizeof(topic), &payload);
        free(payload);
        size_t n = strlen(topic), t = strlen(tail);
        if (n > t && strcmp(topic + n - t, tail) == 0) {
            return i;
        }
    }
    TEST_FAIL_MESSAGE(key);
    return 0;
}

static cJSON *discovery(size_t index, char *topic)
{
    char *payload;
    TEST_ASSERT_EQUAL(ESP_OK, mqtt_ha_discovery(&DEV, index, topic, MQTT_HA_TOPIC_MAX, &payload));
    cJSON *o = cJSON_Parse(payload);
    free(payload);
    TEST_ASSERT_TRUE(cJSON_IsObject(o));
    return o;
}

static const char *str(cJSON *o, const char *key)
{
    const char *s = cJSON_GetStringValue(cJSON_GetObjectItem(o, key));
    TEST_ASSERT_NOT_NULL_MESSAGE(s, key);
    return s;
}

static void test_discovery(void)
{
    char topic[MQTT_HA_TOPIC_MAX];
    size_t n = mqtt_ha_entity_count();
    TEST_ASSERT_EQUAL(39, n);
    // every entity: unique id, device, availability and the shared state topic (not a button)
    for (size_t i = 0; i < n; i++) {
        if (i >= 34) { // entities of earlier versions: their topics are emptied
            char *none;
            TEST_ASSERT_EQUAL(ESP_ERR_NOT_SUPPORTED,
                              mqtt_ha_discovery(&DEV, i, topic, sizeof(topic), &none));
            TEST_ASSERT_NULL(none);
            continue;
        }
        cJSON *o = discovery(i, topic);
        TEST_ASSERT_EQUAL(0, strncmp(topic, "homeassistant/", 14));
        TEST_ASSERT_EQUAL(0, strncmp(str(o, "unique_id"), "ipstube-a1b2c3_", 15));
        TEST_ASSERT_EQUAL_STRING("elekstubehax2/ipstube-a1b2c3/status",
                                 str(o, "availability_topic"));
        if (strstr(topic, "/button/")) {
            TEST_ASSERT_NULL(cJSON_GetObjectItem(o, "state_topic"));
        } else {
            TEST_ASSERT_EQUAL_STRING("elekstubehax2/ipstube-a1b2c3/state", str(o, "state_topic"));
        }
        cJSON *d = cJSON_GetObjectItem(o, "device");
        TEST_ASSERT_EQUAL_STRING("Kitchen clock", str(d, "name"));
        TEST_ASSERT_EQUAL(mqtt_ha_moved(i), strncmp(str(o, "name"), "Night mode", 10) == 0);
        TEST_ASSERT_EQUAL_STRING("IPSTube", str(d, "manufacturer"));
        TEST_ASSERT_EQUAL_STRING(
            "ipstube-a1b2c3",
            cJSON_GetArrayItem(cJSON_GetObjectItem(d, "identifiers"), 0)->valuestring);
        TEST_ASSERT_EQUAL_STRING("v0.3.0", str(d, "sw_version"));
        cJSON_Delete(o);
    }
    TEST_ASSERT_EQUAL_STRING("homeassistant/switch/ipstube-a1b2c3/twelve_hour/config", topic);
    cJSON *o = discovery(0, topic);
    TEST_ASSERT_EQUAL_STRING("homeassistant/light/ipstube-a1b2c3/display/config", topic);
    TEST_ASSERT_EQUAL_STRING("template", str(o, "schema"));
    TEST_ASSERT_EQUAL_STRING("elekstubehax2/ipstube-a1b2c3/display/set", str(o, "command_topic"));
    cJSON *effects = cJSON_GetObjectItem(o, "effect_list");
    TEST_ASSERT_EQUAL(2, cJSON_GetArraySize(effects));
    TEST_ASSERT_EQUAL_STRING("nixie-glow", cJSON_GetArrayItem(effects, 1)->valuestring);
    cJSON_Delete(o);
    o = discovery(2, topic);
    TEST_ASSERT_EQUAL_STRING("homeassistant/select/ipstube-a1b2c3/face/config", topic);
    TEST_ASSERT_EQUAL(2, cJSON_GetArraySize(cJSON_GetObjectItem(o, "options")));
    cJSON_Delete(o);
    o = discovery(entity_index("wifi_signal"), topic);
    TEST_ASSERT_EQUAL_STRING("homeassistant/sensor/ipstube-a1b2c3/wifi_signal/config", topic);
    TEST_ASSERT_NULL(cJSON_GetObjectItem(o, "command_topic"));
    TEST_ASSERT_EQUAL_STRING("diagnostic", str(o, "entity_category"));
    cJSON_Delete(o);
    o = discovery(entity_index("led_speed"), topic);
    TEST_ASSERT_EQUAL_STRING("homeassistant/number/ipstube-a1b2c3/led_speed/config", topic);
    TEST_ASSERT_EQUAL_DOUBLE(10, cJSON_GetObjectItem(o, "min")->valuedouble);
    TEST_ASSERT_EQUAL_DOUBLE(400, cJSON_GetObjectItem(o, "max")->valuedouble);
    TEST_ASSERT_EQUAL_STRING("%", str(o, "unit_of_measurement"));
    TEST_ASSERT_EQUAL_STRING("config", str(o, "entity_category"));
    cJSON_Delete(o);
    o = discovery(entity_index("night_from"), topic);
    TEST_ASSERT_EQUAL_STRING("homeassistant/text/ipstube-a1b2c3/night_from/config", topic);
    TEST_ASSERT_NOT_NULL(cJSON_GetObjectItem(o, "pattern"));
    cJSON_Delete(o);
    o = discovery(entity_index("night_effect"), topic);
    TEST_ASSERT_EQUAL(15, cJSON_GetArraySize(cJSON_GetObjectItem(o, "options")));
    cJSON_Delete(o);
    o = discovery(entity_index("restart"), topic);
    TEST_ASSERT_EQUAL_STRING("PRESS", str(o, "payload_press"));
    TEST_ASSERT_EQUAL_STRING("elekstubehax2/ipstube-a1b2c3/restart/set", str(o, "command_topic"));
    cJSON_Delete(o);
    o = discovery(entity_index("firmware"), topic);
    TEST_ASSERT_EQUAL_STRING("homeassistant/update/ipstube-a1b2c3/firmware/config", topic);
    TEST_ASSERT_EQUAL_STRING("install", str(o, "payload_install"));
    TEST_ASSERT_EQUAL_STRING("elekstubehax2/ipstube-a1b2c3/state", str(o, "state_topic"));
    TEST_ASSERT_NOT_NULL(strstr(str(o, "value_template"), "'latest_version'"));
    TEST_ASSERT_NULL(cJSON_GetObjectItem(o, "latest_version_topic"));
    cJSON_Delete(o);
    // no "Hardware dimming" where the board cannot dim: the topic is emptied
    size_t hw = entity_index("hw_dimming");
    mqtt_ha_device_t plain = DEV;
    plain.hwdim = false;
    char *payload;
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_SUPPORTED,
                      mqtt_ha_discovery(&plain, hw, topic, sizeof(topic), &payload));
    TEST_ASSERT_NULL(payload);
    TEST_ASSERT_EQUAL_STRING("homeassistant/switch/ipstube-a1b2c3/hw_dimming/config", topic);
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG,
                      mqtt_ha_discovery(&DEV, n, topic, sizeof(topic), &payload));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, mqtt_ha_discovery(&DEV, 0, topic, 20, &payload));
}

static cJSON *state(void)
{
    mqtt_ha_live_t live = {.rssi = -61,
                           .uptime = 3600,
                           .ip = "192.0.2.7",
                           .storage_free_kb = 676,
                           .version = "v0.3.0",
                           .latest = "v0.4.0"};
    char *text = mqtt_ha_state_json(&live);
    TEST_ASSERT_NOT_NULL(text);
    cJSON *o = cJSON_Parse(text);
    free(text);
    TEST_ASSERT_TRUE(cJSON_IsObject(o));
    return o;
}

static void test_device_name(void)
{
    char name[64];
    mqtt_ha_device_name("", "IPSTube Tube Clock", "ipstube-a1b2c3", name, sizeof(name));
    TEST_ASSERT_EQUAL_STRING("IPSTube Tube Clock (A1B2C3)", name); // as in v1
    mqtt_ha_device_name(NULL, "IPSTube Tube Clock", "kitchen-clock-a1b2c3", name, sizeof(name));
    TEST_ASSERT_EQUAL_STRING("IPSTube Tube Clock (A1B2C3)", name);
    mqtt_ha_device_name("Kitchen clock", "IPSTube Tube Clock", "ipstube-a1b2c3", name,
                        sizeof(name));
    TEST_ASSERT_EQUAL_STRING("Kitchen clock", name); // dev.name wins
    mqtt_ha_device_name("", "IPSTube Tube Clock", "nodash", name, sizeof(name));
    TEST_ASSERT_EQUAL_STRING("IPSTube Tube Clock", name);
}

static void test_v1_topics(void)
{
    char topic[MQTT_HA_TOPIC_MAX];
    size_t n = mqtt_ha_v1_topic_count();
    TEST_ASSERT_EQUAL(15, n); // fourteen v1 entities + the v1 status topic
    TEST_ASSERT_TRUE(mqtt_ha_v1_topic(&DEV, 0, topic, sizeof(topic)));
    TEST_ASSERT_EQUAL_STRING("homeassistant/light/ipstube-a1b2c3/main/config", topic);
    TEST_ASSERT_TRUE(mqtt_ha_v1_topic(&DEV, 6, topic, sizeof(topic)));
    TEST_ASSERT_EQUAL_STRING("homeassistant/number/ipstube-a1b2c3/rainbow_duration/config", topic);
    TEST_ASSERT_TRUE(mqtt_ha_v1_topic(&DEV, 13, topic, sizeof(topic)));
    TEST_ASSERT_EQUAL_STRING("homeassistant/number/ipstube-a1b2c3/night_backlight/config", topic);
    TEST_ASSERT_TRUE(mqtt_ha_v1_topic(&DEV, 14, topic, sizeof(topic)));
    TEST_ASSERT_EQUAL_STRING("elekstubehax/ipstube-a1b2c3/status", topic);
    TEST_ASSERT_FALSE(mqtt_ha_v1_topic(&DEV, 15, topic, sizeof(topic)));
    // never a topic of v2 itself or of another clock
    for (size_t i = 0; i < n; i++) {
        TEST_ASSERT_TRUE(mqtt_ha_v1_topic(&DEV, i, topic, sizeof(topic)));
        TEST_ASSERT_NOT_NULL(strstr(topic, "/ipstube-a1b2c3/"));
        for (size_t j = 0; j < mqtt_ha_entity_count(); j++) {
            char own[MQTT_HA_TOPIC_MAX];
            char *payload;
            mqtt_ha_discovery(&DEV, j, own, sizeof(own), &payload); // also the retired ones
            free(payload);
            TEST_ASSERT_NOT_EQUAL(0, strcmp(own, topic));
        }
    }
    mqtt_ha_device_t no_disc = DEV;
    no_disc.disc = "";
    TEST_ASSERT_FALSE(mqtt_ha_v1_topic(&no_disc, 0, topic, sizeof(topic)));
    TEST_ASSERT_TRUE(mqtt_ha_v1_topic(&no_disc, 14, topic, sizeof(topic)));
    TEST_ASSERT_FALSE(mqtt_ha_v1_topic(&DEV, 0, topic, 20)); // does not fit
    mqtt_ha_device_t any = DEV;
    any.id = "+"; // the subscription filters
    TEST_ASSERT_TRUE(mqtt_ha_v1_topic(&any, 1, topic, sizeof(topic)));
    TEST_ASSERT_EQUAL_STRING("homeassistant/light/+/back/#", topic);
    TEST_ASSERT_TRUE(mqtt_ha_v1_topic(&any, 14, topic, sizeof(topic)));
    TEST_ASSERT_EQUAL_STRING("elekstubehax/+/status", topic);
}

static bool v1_match(const char *topic)
{
    return mqtt_ha_v1_match(&DEV, topic, strlen(topic));
}

static void test_v1_match(void)
{
    // every name v1 ever used for this clock: same MAC suffix
    TEST_ASSERT_TRUE(v1_match("homeassistant/light/ipstube-a1b2c3/main/config"));
    TEST_ASSERT_TRUE(v1_match("homeassistant/light/f-v2024-a1b2c3/back/config"));
    TEST_ASSERT_TRUE(v1_match("homeassistant/switch/ipstube_gen1-a1b2c3/blank_zero_hours/config"));
    TEST_ASSERT_TRUE(v1_match("homeassistant/number/x-a1b2c3/rainbow_duration/config"));
    TEST_ASSERT_TRUE(v1_match("elekstubehax/old-name-a1b2c3/status"));
    TEST_ASSERT_TRUE(v1_match("homeassistant/switch/ipstube-a1b2c3/tz_auto/config"));
    TEST_ASSERT_TRUE(v1_match("homeassistant/number/ipstube-a1b2c3/night_backlight/config"));
    // v1 cut topics to 63 characters
    TEST_ASSERT_TRUE(v1_match("homeassistant/number/ipstube-gen3-a1b2c3/rainbow_duration/confi"));
    TEST_ASSERT_TRUE(v1_match("homeassistant/switch/ipstube-gen3-a1b2c3/use_twelve_hours/c"));
    TEST_ASSERT_FALSE(v1_match("homeassistant/switch/ipstube-a1b2c3/use_twelve_hours/"));
    TEST_ASSERT_FALSE(v1_match("homeassistant/switch/ipstube-a1b2c3/use_twelve_hours/configx"));
    TEST_ASSERT_FALSE(v1_match("homeassistant/switch/ipstube-a1b2c3/use_twelve_hours/conf/x"));
    // another clock, a v2 entity, a malformed or unrelated topic
    TEST_ASSERT_FALSE(v1_match("homeassistant/light/ipstube-a1b2c4/main/config"));
    TEST_ASSERT_FALSE(v1_match("homeassistant/light/ipstube-a1b2c3/display/config"));
    TEST_ASSERT_FALSE(v1_match("homeassistant/light/-a1b2c3/main/config"));
    TEST_ASSERT_FALSE(v1_match("homeassistant/light/a/b-a1b2c3/main/config"));
    TEST_ASSERT_FALSE(v1_match("homeassistant/sensor/ipstube-a1b2c3/main/config"));
    TEST_ASSERT_FALSE(v1_match("elekstubehax2/ipstube-a1b2c3/status"));
    TEST_ASSERT_FALSE(v1_match("elekstubehax/ipstube-a1b2c3/state"));
    TEST_ASSERT_FALSE(mqtt_ha_v1_match(&DEV, "elekstubehax/ipstube-a1b2c3/status", 20));
    mqtt_ha_device_t no_disc = DEV;
    no_disc.disc = "";
    const char *t = "homeassistant/light/ipstube-a1b2c3/main/config";
    TEST_ASSERT_FALSE(mqtt_ha_v1_match(&no_disc, t, strlen(t)));
    t = "elekstubehax/ipstube-a1b2c3/status";
    TEST_ASSERT_TRUE(mqtt_ha_v1_match(&no_disc, t, strlen(t)));
}

static void test_state(void)
{
    setup();
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_str("clock.face", "nixie-glow"));
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_int("led.color", 0x102030));
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_int("led.mode", 3));
    TEST_ASSERT_EQUAL(ESP_OK, cfg_set_bool("clock.24h", false));
    cJSON *o = state();
    cJSON *d = cJSON_GetObjectItem(o, "display");
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(d, "on")));
    TEST_ASSERT_EQUAL(255, cJSON_GetObjectItem(d, "brightness")->valueint);
    TEST_ASSERT_EQUAL_STRING("nixie-glow", str(d, "effect"));
    cJSON *b = cJSON_GetObjectItem(o, "backlight");
    TEST_ASSERT_EQUAL_STRING("Pulse", str(b, "effect"));
    TEST_ASSERT_EQUAL(0x10, cJSON_GetObjectItem(b, "r")->valueint);
    TEST_ASSERT_EQUAL(0x20, cJSON_GetObjectItem(b, "g")->valueint);
    TEST_ASSERT_EQUAL(0x30, cJSON_GetObjectItem(b, "b")->valueint);
    TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItem(o, "format_24h")));
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(o, "night_mode"))); // on by default
    TEST_ASSERT_EQUAL(-61, cJSON_GetObjectItem(o, "rssi")->valueint);
    TEST_ASSERT_EQUAL(3600, cJSON_GetObjectItem(o, "uptime")->valueint);
    // settings in Home Assistant units
    TEST_ASSERT_EQUAL_STRING("22:00", str(o, "night_from"));
    TEST_ASSERT_EQUAL_STRING("07:00", str(o, "night_to"));
    TEST_ASSERT_EQUAL_DOUBLE(20, cJSON_GetObjectItem(o, "night_display")->valuedouble); // 51
    TEST_ASSERT_EQUAL_DOUBLE(10, cJSON_GetObjectItem(o, "night_leds")->valuedouble);    // 26
    TEST_ASSERT_EQUAL_STRING("As by day", str(o, "night_effect"));
    TEST_ASSERT_EQUAL_STRING("Red", str(o, "led_color2"));
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(o, "hw_dimming")));
    TEST_ASSERT_EQUAL_STRING("Europe/Berlin", str(o, "time_zone"));
    // diagnostics and firmware
    TEST_ASSERT_EQUAL_STRING("192.0.2.7", str(o, "ip"));
    TEST_ASSERT_EQUAL(676, cJSON_GetObjectItem(o, "storage_free")->valueint);
    cJSON *fw = cJSON_GetObjectItem(o, "fw");
    TEST_ASSERT_EQUAL_STRING("v0.3.0", str(fw, "installed"));
    TEST_ASSERT_EQUAL_STRING("v0.4.0", str(fw, "latest"));
    TEST_ASSERT_TRUE(cJSON_IsNull(cJSON_GetObjectItem(fw, "progress")));
    TEST_ASSERT_EQUAL_STRING("", str(fw, "error"));
    cJSON_Delete(o);
    // no newer release known: latest = installed, so Home Assistant offers no update
    mqtt_ha_live_t live = {.version = "v0.3.0"};
    char *text = mqtt_ha_state_json(&live);
    o = cJSON_Parse(text);
    free(text);
    TEST_ASSERT_EQUAL_STRING("v0.3.0", str(cJSON_GetObjectItem(o, "fw"), "latest"));
    TEST_ASSERT_EQUAL_STRING("", str(o, "ip"));
    cJSON_Delete(o);
    // an install shows its progress, a failed one the reason
    live.installing = true;
    live.progress = 40;
    live.fw_error = "HTTP 618";
    text = mqtt_ha_state_json(&live);
    o = cJSON_Parse(text);
    free(text);
    fw = cJSON_GetObjectItem(o, "fw");
    TEST_ASSERT_EQUAL(40, cJSON_GetObjectItem(fw, "progress")->valueint);
    TEST_ASSERT_EQUAL_STRING("HTTP 618", str(fw, "error"));
    cJSON_Delete(o);
}

static void test_command_topics(void)
{
    char e[24];
    const char *t = "elekstubehax2/ipstube-a1b2c3/display/set";
    TEST_ASSERT_TRUE(
        mqtt_ha_command_entity("elekstubehax2", "ipstube-a1b2c3", t, strlen(t), e, sizeof(e)));
    TEST_ASSERT_EQUAL_STRING("display", e);
    const char *bad[] = {
        "elekstubehax2/ipstube-a1b2c3/state",        "elekstubehax2/other/display/set",
        "elekstubehax2/ipstube-a1b2c3//set",         "elekstubehax2/ipstube-a1b2c3/a/b/set",
        "elekstubehax2X/ipstube-a1b2c3/display/set", "elekstubehax2/ipstube-a1b2c3/set",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        TEST_ASSERT_FALSE_MESSAGE(mqtt_ha_command_entity("elekstubehax2", "ipstube-a1b2c3", bad[i],
                                                         strlen(bad[i]), e, sizeof(e)),
                                  bad[i]);
    }
}

/** Run a command through the same path as the firmware: command -> patch -> api_config_patch. */
static esp_err_t run(const char *entity, const char *payload, mqtt_ha_memory_t *mem)
{
    char *patch;
    esp_err_t err = mqtt_ha_command(entity, payload, strlen(payload), false, mem, &patch);
    if (err != ESP_OK) {
        return err;
    }
    char msg[96];
    err = api_config_patch(patch, strlen(patch), msg, sizeof(msg));
    free(patch);
    return err;
}

static int32_t value(const char *key)
{
    int32_t v = -1;
    cfg_get_int(key, &v);
    return v;
}

static void test_display_light(void)
{
    setup();
    mqtt_ha_memory_t mem = MQTT_HA_MEMORY_INIT;
    TEST_ASSERT_EQUAL(ESP_OK, run("display", "{\"state\":\"on\",\"brightness\":100}", &mem));
    TEST_ASSERT_EQUAL(100, value("disp.bright"));
    TEST_ASSERT_EQUAL(ESP_OK, run("display", "{\"state\":\"off\"}", &mem));
    TEST_ASSERT_EQUAL(0, value("disp.on"));
    TEST_ASSERT_EQUAL(100, value("disp.bright"));
    TEST_ASSERT_EQUAL(ESP_OK, run("display", "{\"state\":\"on\"}", &mem)); // back to 100
    TEST_ASSERT_EQUAL(1, value("disp.on"));
    TEST_ASSERT_EQUAL(100, value("disp.bright"));
    TEST_ASSERT_EQUAL(ESP_OK, run("display", "{\"state\":\"on\",\"effect\":\"minimal\"}", &mem));
    char face[32];
    cfg_get_str("clock.face", face, sizeof(face));
    TEST_ASSERT_EQUAL_STRING("minimal", face);
    TEST_ASSERT_EQUAL(100, value("disp.bright"));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, run("display", "{\"state\":\"dim\"}", &mem));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, run("display", "not json", &mem));
}

static void test_backlight_light(void)
{
    setup();
    mqtt_ha_memory_t mem = MQTT_HA_MEMORY_INIT;
    TEST_ASSERT_EQUAL(ESP_OK, run("backlight", "{\"state\":\"on\",\"effect\":\"Rainbow\"}", &mem));
    TEST_ASSERT_EQUAL(2, value("led.mode"));
    TEST_ASSERT_EQUAL(ESP_OK, run("backlight", "{\"state\":\"off\"}", &mem));
    TEST_ASSERT_EQUAL(0, value("led.mode"));
    TEST_ASSERT_EQUAL(
        ESP_OK,
        run("backlight", "{\"state\":\"on\",\"r\":255,\"g\":16,\"b\":0,\"brightness\":40}", &mem));
    TEST_ASSERT_EQUAL(2, value("led.mode")); // the effect from before "off"
    TEST_ASSERT_EQUAL(0xFF1000, value("led.color"));
    TEST_ASSERT_EQUAL(40, value("led.bright"));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG,
                      run("backlight", "{\"state\":\"on\",\"effect\":\"Disco\"}", &mem));
    TEST_ASSERT_EQUAL(2, value("led.mode"));
}

static void test_stripe_light(void)
{
    setup();
    mqtt_ha_memory_t mem = MQTT_HA_MEMORY_INIT;
    // only on clocks with a stripe
    mqtt_ha_device_t plain = DEV;
    plain.stripe = false;
    char topic[MQTT_HA_TOPIC_MAX], *payload;
    size_t i = entity_index("stripe");
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_SUPPORTED,
                      mqtt_ha_discovery(&plain, i, topic, sizeof(topic), &payload));
    cJSON *o = discovery(i, topic);
    cJSON *list = cJSON_GetObjectItem(o, "effect_list");
    TEST_ASSERT_EQUAL(14, cJSON_GetArraySize(list));
    TEST_ASSERT_EQUAL_STRING("As the tubes", cJSON_GetArrayItem(list, 0)->valuestring);
    TEST_ASSERT_EQUAL_STRING("{{ value_json.stripe.r }}", str(o, "red_template"));
    cJSON_Delete(o);
    // by default it follows the tubes
    o = state();
    cJSON *l = cJSON_GetObjectItem(o, "stripe");
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(l, "on")));
    TEST_ASSERT_EQUAL_STRING("As the tubes", str(l, "effect"));
    cJSON_Delete(o);
    TEST_ASSERT_EQUAL(ESP_OK, run("stripe", "{\"state\":\"off\"}", &mem));
    TEST_ASSERT_EQUAL(0, value("led2.mode"));
    TEST_ASSERT_EQUAL(1, value("led.mode")); // the tubes stay on
    TEST_ASSERT_EQUAL(ESP_OK, run("stripe", "{\"state\":\"on\",\"brightness\":90}", &mem));
    TEST_ASSERT_EQUAL(-1, value("led2.mode"));
    TEST_ASSERT_EQUAL(90, value("led2.bright"));
    // a colour of its own needs an effect of its own
    TEST_ASSERT_EQUAL(ESP_OK, run("stripe", "{\"state\":\"on\",\"r\":0,\"g\":0,\"b\":255}", &mem));
    TEST_ASSERT_EQUAL(1, value("led2.mode"));
    TEST_ASSERT_EQUAL(0x0000FF, value("led2.color"));
    TEST_ASSERT_EQUAL(ESP_OK, run("stripe", "{\"state\":\"on\",\"effect\":\"Duo scanner\"}", &mem));
    TEST_ASSERT_EQUAL(13, value("led2.mode"));
    TEST_ASSERT_EQUAL(ESP_OK,
                      run("stripe", "{\"state\":\"on\",\"effect\":\"As the tubes\"}", &mem));
    TEST_ASSERT_EQUAL(-1, value("led2.mode"));
    // the tubes are off: "on" must give light
    TEST_ASSERT_EQUAL(ESP_OK, run("backlight", "{\"state\":\"off\"}", &mem));
    TEST_ASSERT_EQUAL(ESP_OK, run("stripe", "{\"state\":\"on\"}", &mem));
    TEST_ASSERT_EQUAL(1, value("led2.mode"));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG,
                      run("backlight", "{\"state\":\"on\",\"effect\":\"As the tubes\"}", &mem));
    TEST_ASSERT_EQUAL(ESP_OK, run("led_speed", "50", &mem));
    TEST_ASSERT_EQUAL(50, value("led.speed"));
    TEST_ASSERT_EQUAL(ESP_OK, run("stripe_reverse", "ON", &mem));
    TEST_ASSERT_EQUAL(1, value("led2.rev"));
}

static void test_night_levels(void)
{
    setup();
    mqtt_ha_memory_t mem = MQTT_HA_MEMORY_INIT;
    char *patch;
    char msg[96];
    // at night the lights set and show night.bright / night.led, as the on-device menu does
    const char *cmds[][2] = {{"display", "{\"state\":\"on\",\"brightness\":20}"},
                             {"backlight", "{\"state\":\"on\",\"brightness\":10}"}};
    for (size_t i = 0; i < 2; i++) {
        TEST_ASSERT_EQUAL(ESP_OK, mqtt_ha_command(cmds[i][0], cmds[i][1], strlen(cmds[i][1]), true,
                                                  &mem, &patch));
        TEST_ASSERT_EQUAL(ESP_OK, api_config_patch(patch, strlen(patch), msg, sizeof(msg)));
        free(patch);
    }
    TEST_ASSERT_EQUAL(20, value("night.bright"));
    TEST_ASSERT_EQUAL(10, value("night.led"));
    TEST_ASSERT_EQUAL(255, value("disp.bright")); // day levels untouched
    TEST_ASSERT_EQUAL(128, value("led.bright"));
    const char *off = "{\"state\":\"off\"}";
    TEST_ASSERT_EQUAL(ESP_OK, mqtt_ha_command("display", off, strlen(off), true, &mem, &patch));
    TEST_ASSERT_EQUAL(ESP_OK, api_config_patch(patch, strlen(patch), msg, sizeof(msg)));
    free(patch);
    TEST_ASSERT_EQUAL(0, value("disp.on")); // off by day too, the levels stay
    TEST_ASSERT_EQUAL(20, value("night.bright"));
    TEST_ASSERT_EQUAL(255, value("disp.bright"));

    mqtt_ha_live_t live = {.night = true};
    char *text = mqtt_ha_state_json(&live);
    cJSON *o = cJSON_Parse(text);
    free(text);
    cJSON *d = cJSON_GetObjectItem(o, "display");
    TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItem(d, "on")));
    TEST_ASSERT_EQUAL(20, cJSON_GetObjectItem(d, "brightness")->valueint);
    TEST_ASSERT_EQUAL(
        10, cJSON_GetObjectItem(cJSON_GetObjectItem(o, "backlight"), "brightness")->valueint);
    cJSON_Delete(o);
    live.night = false; // by day the same lights show the day levels
    text = mqtt_ha_state_json(&live);
    o = cJSON_Parse(text);
    free(text);
    TEST_ASSERT_EQUAL(
        255, cJSON_GetObjectItem(cJSON_GetObjectItem(o, "display"), "brightness")->valueint);
    cJSON_Delete(o);
}

static void test_select_and_switches(void)
{
    setup();
    mqtt_ha_memory_t mem = MQTT_HA_MEMORY_INIT;
    TEST_ASSERT_EQUAL(ESP_OK, run("face", "nixie-glow", &mem));
    char face[32];
    cfg_get_str("clock.face", face, sizeof(face));
    TEST_ASSERT_EQUAL_STRING("nixie-glow", face);
    TEST_ASSERT_EQUAL(ESP_OK, run("format_24h", "OFF", &mem));
    TEST_ASSERT_EQUAL(0, value("clock.24h"));
    TEST_ASSERT_EQUAL(1, value("clock.lead0")); // on by default
    TEST_ASSERT_EQUAL(ESP_OK, run("leading_zero", "OFF", &mem));
    TEST_ASSERT_EQUAL(0, value("clock.lead0"));
    TEST_ASSERT_EQUAL(ESP_OK, run("leading_zero", "ON", &mem));
    TEST_ASSERT_EQUAL(1, value("clock.lead0"));
    TEST_ASSERT_EQUAL(ESP_OK, run("night_mode", "ON", &mem));
    TEST_ASSERT_EQUAL(1, value("night.on"));
    TEST_ASSERT_EQUAL(ESP_OK, run("night_mode", "OFF", &mem));
    TEST_ASSERT_EQUAL(0, value("night.on"));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, run("night_mode", "on", &mem));
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, run("uptime", "1", &mem));
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, run("bogus", "ON", &mem));
}

static esp_err_t run_at_night(const char *payload, mqtt_ha_memory_t *mem)
{
    char *patch, msg[96];
    esp_err_t err = mqtt_ha_command("backlight", payload, strlen(payload), true, mem, &patch);
    if (err == ESP_OK) {
        err = api_config_patch(patch, strlen(patch), msg, sizeof(msg));
        free(patch);
    }
    return err;
}

static void expect_backlight(bool night, bool on, const char *effect)
{
    mqtt_ha_live_t live = {.night = night};
    char *text = mqtt_ha_state_json(&live);
    cJSON *o = cJSON_Parse(text);
    free(text);
    cJSON *b = cJSON_GetObjectItem(o, "backlight");
    TEST_ASSERT_EQUAL(on, cJSON_IsTrue(cJSON_GetObjectItem(b, "on")));
    TEST_ASSERT_EQUAL_STRING(effect, str(b, "effect"));
    cJSON_Delete(o);
}

static void test_date(void)
{
    setup();
    mqtt_ha_memory_t mem = MQTT_HA_MEMORY_INIT;
    char topic[MQTT_HA_TOPIC_MAX];
    cJSON *o = discovery(entity_index("date"), topic);
    TEST_ASSERT_EQUAL(3, cJSON_GetArraySize(cJSON_GetObjectItem(o, "options")));
    TEST_ASSERT_EQUAL_STRING("{{ value_json.date }}", str(o, "value_template"));
    cJSON_Delete(o);
    TEST_ASSERT_EQUAL(ESP_OK, run("date", "Alternating", &mem));
    TEST_ASSERT_EQUAL(1, value("date.mode"));
    TEST_ASSERT_EQUAL(ESP_OK, run("date_format", "Year month day", &mem));
    TEST_ASSERT_EQUAL(2, value("date.format"));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, run("date", "Sometimes", &mem));
    TEST_ASSERT_EQUAL(ESP_OK, run("date_every", "300", &mem));
    TEST_ASSERT_EQUAL(300, value("date.every"));
    mqtt_ha_live_t live = {0};
    char *text = mqtt_ha_state_json(&live);
    o = cJSON_Parse(text);
    free(text);
    TEST_ASSERT_EQUAL_STRING("Alternating", str(o, "date"));
    TEST_ASSERT_EQUAL_STRING("Year month day", str(o, "date_format"));
    cJSON_Delete(o);
}

static void test_four_digit_settings(void)
{
    setup();
    mqtt_ha_memory_t mem = MQTT_HA_MEMORY_INIT;
    TEST_ASSERT_EQUAL(ESP_OK, run("clock_digits", "HH:MM right", &mem));
    TEST_ASSERT_EQUAL(2, value("clock.digits"));
    TEST_ASSERT_EQUAL(ESP_OK, run("colon_blink", "OFF", &mem));
    TEST_ASSERT_EQUAL(0, value("clock.blink"));
    TEST_ASSERT_EQUAL(ESP_OK, run("am_pm", "OFF", &mem));
    TEST_ASSERT_EQUAL(0, value("clock.ampm"));
}

static void test_night_effect_and_colour_2(void)
{
    setup();
    mqtt_ha_memory_t mem = MQTT_HA_MEMORY_INIT;
    TEST_ASSERT_EQUAL(ESP_OK, run("led_color2", "Blue", &mem));
    TEST_ASSERT_EQUAL(0x7FACFF, value("led.color2")); // blue of Home Assistant's light dialog
    TEST_ASSERT_EQUAL(ESP_OK, run("led_color2", "Cyan", &mem)); // the last one of the list
    TEST_ASSERT_EQUAL(0x00FFFF, value("led.color2"));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, run("led_color2", "Custom", &mem));
    TEST_ASSERT_EQUAL(ESP_OK, run("night_effect", "Candle", &mem));
    TEST_ASSERT_EQUAL(10, value("night.mode"));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, run("night_effect", "Disco", &mem));
    expect_backlight(false, true, "Constant");
    expect_backlight(true, true, "Candle");
    // an effect chosen at night changes the one of the night
    TEST_ASSERT_EQUAL(ESP_OK, run_at_night("{\"state\":\"on\",\"effect\":\"Breath\"}", &mem));
    TEST_ASSERT_EQUAL(4, value("night.mode"));
    TEST_ASSERT_EQUAL(1, value("led.mode"));
    // off at night; "on" then lights them as by day
    TEST_ASSERT_EQUAL(ESP_OK, run("night_effect", "Off", &mem));
    expect_backlight(true, false, "");
    expect_backlight(false, true, "Constant");
    TEST_ASSERT_EQUAL(ESP_OK, run_at_night("{\"state\":\"on\"}", &mem));
    expect_backlight(true, true, "Constant");
    TEST_ASSERT_EQUAL(ESP_OK, run("night_effect", "As by day", &mem));
    TEST_ASSERT_EQUAL(-1, value("night.mode"));
}

static void test_numbers_times_texts(void)
{
    setup();
    mqtt_ha_memory_t mem = MQTT_HA_MEMORY_INIT;
    TEST_ASSERT_EQUAL(ESP_OK, run("night_display", "40", &mem));
    TEST_ASSERT_EQUAL(102, value("night.bright")); // 40 % of 255
    TEST_ASSERT_EQUAL(ESP_OK, run("night_leds", "0", &mem));
    TEST_ASSERT_EQUAL(0, value("night.led"));
    TEST_ASSERT_EQUAL(ESP_OK, run("led_speed", "60", &mem));
    TEST_ASSERT_EQUAL(60, value("led.speed"));
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, run("led_pulse", "60", &mem)); // of earlier versions
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, run("led_count", "34", &mem));
    TEST_ASSERT_EQUAL(ESP_OK, run("hw_dimming", "OFF", &mem));
    TEST_ASSERT_EQUAL(0, value("disp.hwdim"));
    // out of range or not a number: refused, nothing changes
    TEST_ASSERT_NOT_EQUAL(ESP_OK, run("led_speed", "500", &mem));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, run("led_speed", "fast", &mem));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, run("led_speed", "", &mem));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, run("led_speed", "nan", &mem));
    TEST_ASSERT_EQUAL(60, value("led.speed"));
    // times
    TEST_ASSERT_EQUAL(ESP_OK, run("night_from", "23:30", &mem));
    TEST_ASSERT_EQUAL(23 * 60 + 30, value("night.start"));
    TEST_ASSERT_EQUAL(ESP_OK, run("night_to", "6:05", &mem));
    TEST_ASSERT_EQUAL(6 * 60 + 5, value("night.end"));
    const char *bad[] = {"24:00", "12:60", "1230", "12:3", ":30", "123:00", "ab:cd", ""};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        TEST_ASSERT_EQUAL_MESSAGE(ESP_ERR_INVALID_ARG, run("night_from", bad[i], &mem), bad[i]);
    }
    TEST_ASSERT_EQUAL(23 * 60 + 30, value("night.start"));
    // text
    TEST_ASSERT_EQUAL(ESP_OK, run("time_zone", "America/Bogota", &mem));
    char tz[48];
    cfg_get_str("time.tz", tz, sizeof(tz));
    TEST_ASSERT_EQUAL_STRING("America/Bogota", tz);
    // actions are no settings
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, run("restart", "PRESS", &mem));
    TEST_ASSERT_EQUAL(ESP_ERR_NOT_FOUND, run("firmware", "install", &mem));
}

static void test_actions(void)
{
    TEST_ASSERT_EQUAL(MQTT_HA_RESTART, mqtt_ha_action("restart", "PRESS", 5));
    TEST_ASSERT_EQUAL(MQTT_HA_INSTALL, mqtt_ha_action("firmware", "install", 7));
    TEST_ASSERT_EQUAL(MQTT_HA_NO_ACTION, mqtt_ha_action("restart", "PRES", 4));
    TEST_ASSERT_EQUAL(MQTT_HA_NO_ACTION, mqtt_ha_action("firmware", "PRESS", 5));
    TEST_ASSERT_EQUAL(MQTT_HA_NO_ACTION, mqtt_ha_action("display", "PRESS", 5));
}

static void check_url(const char *expected, const char *setting)
{
    char url[MQTT_HA_URL_MAX];
    TEST_ASSERT_EQUAL(ESP_OK, mqtt_ha_broker_url(setting, url, sizeof(url)));
    TEST_ASSERT_EQUAL_STRING(expected, url);
}

static void test_broker_url(void)
{
    // a given protocol stays
    check_url("mqtt://homeassistant.local", "mqtt://homeassistant.local");
    check_url("mqtts://broker.lan:1234", "mqtts://broker.lan:1234");
    check_url("mqtt://broker.lan:8883", "mqtt://broker.lan:8883");
    check_url("wss://broker.lan/mqtt", "wss://broker.lan/mqtt");
    // a missing one is added, by port
    check_url("mqtt://homeassistant.local", "homeassistant.local");
    check_url("mqtt://192.0.2.1:1883", "192.0.2.1:1883");
    check_url("mqtts://broker.lan:8883", "broker.lan:8883");
    check_url("mqtts://user:pw@broker.lan:8883/", "user:pw@broker.lan:8883/");
    check_url("mqtt://broker.lan:18883", "broker.lan:18883");
    check_url("mqtt://broker.lan:88830", "broker.lan:88830");
    check_url("mqtt://broker.lan/a:8883", "broker.lan/a:8883");
    // spaces around it
    check_url("mqtt://broker.lan", "  broker.lan \t");
    check_url("mqtts://broker.lan", " mqtts://broker.lan\n");
    check_url("mqtts://broker.lan:8883", "broker.lan:8883 ");
    check_url("", "");
    check_url("", "   ");

    // the longest setting fits, also with the longer protocol
    char longest[64], url[MQTT_HA_URL_MAX];
    memset(longest, 'a', sizeof(longest) - 1);
    memcpy(longest + sizeof(longest) - 6, ":8883", 6);
    TEST_ASSERT_EQUAL(ESP_OK, mqtt_ha_broker_url(longest, url, sizeof(url)));
    TEST_ASSERT_EQUAL(MQTT_HA_URL_MAX - 1, strlen(url));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, mqtt_ha_broker_url(longest, url, sizeof(url) - 1));
    TEST_ASSERT_EQUAL_STRING("", url);
}

void run_mqtt_ha_tests(void)
{
    RUN_TEST(test_broker_url);
    RUN_TEST(test_discovery);
    RUN_TEST(test_device_name);
    RUN_TEST(test_v1_topics);
    RUN_TEST(test_v1_match);
    RUN_TEST(test_state);
    RUN_TEST(test_command_topics);
    RUN_TEST(test_display_light);
    RUN_TEST(test_backlight_light);
    RUN_TEST(test_stripe_light);
    RUN_TEST(test_night_levels);
    RUN_TEST(test_select_and_switches);
    RUN_TEST(test_numbers_times_texts);
    RUN_TEST(test_date);
    RUN_TEST(test_four_digit_settings);
    RUN_TEST(test_night_effect_and_colour_2);
    RUN_TEST(test_actions);
}
