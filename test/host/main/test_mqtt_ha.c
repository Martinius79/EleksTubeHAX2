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
};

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
    TEST_ASSERT_EQUAL(8, n);
    // every entity: unique id, device, availability and the shared state topic
    for (size_t i = 0; i < n; i++) {
        cJSON *o = discovery(i, topic);
        TEST_ASSERT_EQUAL(0, strncmp(topic, "homeassistant/", 14));
        TEST_ASSERT_EQUAL(0, strncmp(str(o, "unique_id"), "ipstube-a1b2c3_", 15));
        TEST_ASSERT_EQUAL_STRING("elekstubehax2/ipstube-a1b2c3/status",
                                 str(o, "availability_topic"));
        TEST_ASSERT_EQUAL_STRING("elekstubehax2/ipstube-a1b2c3/state", str(o, "state_topic"));
        cJSON *d = cJSON_GetObjectItem(o, "device");
        TEST_ASSERT_EQUAL_STRING("Kitchen clock", str(d, "name"));
        TEST_ASSERT_EQUAL_STRING("IPSTube", str(d, "manufacturer"));
        TEST_ASSERT_EQUAL_STRING(
            "ipstube-a1b2c3",
            cJSON_GetArrayItem(cJSON_GetObjectItem(d, "identifiers"), 0)->valuestring);
        TEST_ASSERT_EQUAL_STRING("v0.3.0", str(d, "sw_version"));
        cJSON_Delete(o);
    }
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
    o = discovery(6, topic);
    TEST_ASSERT_EQUAL_STRING("homeassistant/sensor/ipstube-a1b2c3/wifi_signal/config", topic);
    TEST_ASSERT_NULL(cJSON_GetObjectItem(o, "command_topic"));
    TEST_ASSERT_EQUAL_STRING("diagnostic", str(o, "entity_category"));
    cJSON_Delete(o);
    char *payload;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG,
                      mqtt_ha_discovery(&DEV, n, topic, sizeof(topic), &payload));
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, mqtt_ha_discovery(&DEV, 0, topic, 20, &payload));
}

static cJSON *state(void)
{
    mqtt_ha_live_t live = {.rssi = -61, .uptime = 3600};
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
            TEST_ASSERT_EQUAL(ESP_OK, mqtt_ha_discovery(&DEV, j, own, sizeof(own), &payload));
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
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(o, "twelve_hour")));
    TEST_ASSERT_TRUE(cJSON_IsTrue(cJSON_GetObjectItem(o, "night_mode"))); // on by default
    TEST_ASSERT_EQUAL(-61, cJSON_GetObjectItem(o, "rssi")->valueint);
    TEST_ASSERT_EQUAL(3600, cJSON_GetObjectItem(o, "uptime")->valueint);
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
    TEST_ASSERT_EQUAL(0, value("disp.bright"));
    TEST_ASSERT_EQUAL(ESP_OK, run("display", "{\"state\":\"on\"}", &mem)); // back to 100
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
    TEST_ASSERT_EQUAL(0, value("night.bright"));
    TEST_ASSERT_EQUAL(255, value("disp.bright"));

    mqtt_ha_live_t live = {.night = true};
    char *text = mqtt_ha_state_json(&live);
    cJSON *o = cJSON_Parse(text);
    free(text);
    cJSON *d = cJSON_GetObjectItem(o, "display");
    TEST_ASSERT_TRUE(cJSON_IsFalse(cJSON_GetObjectItem(d, "on")));
    TEST_ASSERT_EQUAL(0, cJSON_GetObjectItem(d, "brightness")->valueint);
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
    TEST_ASSERT_EQUAL(ESP_OK, run("twelve_hour", "ON", &mem));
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

void run_mqtt_ha_tests(void)
{
    RUN_TEST(test_discovery);
    RUN_TEST(test_device_name);
    RUN_TEST(test_v1_topics);
    RUN_TEST(test_v1_match);
    RUN_TEST(test_state);
    RUN_TEST(test_command_topics);
    RUN_TEST(test_display_light);
    RUN_TEST(test_backlight_light);
    RUN_TEST(test_night_levels);
    RUN_TEST(test_select_and_switches);
}
