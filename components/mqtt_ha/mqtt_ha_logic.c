// SPDX-License-Identifier: GPL-3.0-or-later
// Pure part of MQTT / Home Assistant (Phase 6): discovery, state JSON, commands -> settings patch.

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "config.h"
#include "mqtt_ha.h"

typedef enum {
    KIND_LIGHT_DISPLAY,
    KIND_LIGHT_BACKLIGHT,
    KIND_SELECT,
    KIND_SWITCH,
    KIND_SENSOR
} kind_t;

typedef struct {
    const char *key; // entity id, part of topics and unique_id
    const char *component;
    kind_t kind;
    const char *name;
    const char *icon;
} entity_t;

static const entity_t ENTITIES[] = {
    {"display", "light", KIND_LIGHT_DISPLAY, "Display", "mdi:clock-digital"},
    {"backlight", "light", KIND_LIGHT_BACKLIGHT, "Backlight", "mdi:television-ambient-light"},
    {"face", "select", KIND_SELECT, "Clock face", "mdi:palette"},
    {"twelve_hour", "switch", KIND_SWITCH, "12-hour format", "mdi:timeline-clock"},
    {"leading_zero", "switch", KIND_SWITCH, "Leading zero", "mdi:numeric-0-box-outline"},
    {"night_mode", "switch", KIND_SWITCH, "Night mode", "mdi:weather-night"},
    {"wifi_signal", "sensor", KIND_SENSOR, "WiFi signal", "mdi:wifi"},
    {"uptime", "sensor", KIND_SENSOR, "Uptime", "mdi:timer-outline"},
};
#define ENTITY_COUNT (sizeof(ENTITIES) / sizeof(ENTITIES[0]))

// led.mode 1..4; 0 is "off"
static const char *const LED_EFFECTS[] = {"Constant", "Rainbow", "Pulse", "Breath"};
#define LED_EFFECT_COUNT (sizeof(LED_EFFECTS) / sizeof(LED_EFFECTS[0]))

// Home Assistant fills these command templates; the clock parses the JSON in mqtt_ha_command().
static const char ON_TEMPLATE_DISPLAY[] =
    "{\"state\":\"on\""
    "{%- if brightness is defined -%},\"brightness\":{{ brightness }}{%- endif -%}"
    "{%- if effect is defined -%},\"effect\":{{ effect | tojson }}{%- endif -%}}";
static const char ON_TEMPLATE_BACKLIGHT[] =
    "{\"state\":\"on\""
    "{%- if brightness is defined -%},\"brightness\":{{ brightness }}{%- endif -%}"
    "{%- if red is defined -%},\"r\":{{ red }},\"g\":{{ green }},\"b\":{{ blue }}{%- endif -%}"
    "{%- if effect is defined -%},\"effect\":{{ effect | tojson }}{%- endif -%}}";
static const char OFF_TEMPLATE[] = "{\"state\":\"off\"}";

void mqtt_ha_device_name(const char *dev_name, const char *model, const char *id, char *out,
                         size_t size)
{
    if (dev_name && *dev_name) {
        snprintf(out, size, "%s", dev_name);
        return;
    }
    const char *dash = id ? strrchr(id, '-') : NULL;
    char suffix[16] = "";
    if (dash && dash[1]) {
        size_t n = 0;
        for (const char *p = dash + 1; *p && n < sizeof(suffix) - 1; p++) {
            suffix[n++] = (char)toupper((unsigned char)*p);
        }
        suffix[n] = '\0';
    }
    if (suffix[0]) {
        snprintf(out, size, "%s (%s)", model, suffix);
    } else {
        snprintf(out, size, "%s", model);
    }
}

size_t mqtt_ha_entity_count(void)
{
    return ENTITY_COUNT;
}

static int32_t get_int(const char *key)
{
    int32_t v = 0;
    cfg_get_int(key, &v);
    return v;
}

static void topic_into(char *out, size_t size, const mqtt_ha_device_t *dev, const char *tail)
{
    snprintf(out, size, "%s/%s/%s", dev->base, dev->id, tail);
}

static void add_topic(cJSON *o, const char *field, const mqtt_ha_device_t *dev, const char *tail)
{
    char t[MQTT_HA_TOPIC_MAX];
    topic_into(t, sizeof(t), dev, tail);
    cJSON_AddStringToObject(o, field, t);
}

static void add_names(cJSON *o, const char *field, const char *const *names, size_t n)
{
    cJSON *a = cJSON_AddArrayToObject(o, field);
    for (size_t i = 0; i < n; i++) {
        cJSON_AddItemToArray(a, cJSON_CreateString(names[i]));
    }
}

esp_err_t mqtt_ha_discovery(const mqtt_ha_device_t *dev, size_t index, char *topic,
                            size_t topic_size, char **payload)
{
    *payload = NULL;
    if (index >= ENTITY_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }
    const entity_t *e = &ENTITIES[index];
    int n =
        snprintf(topic, topic_size, "%s/%s/%s/%s/config", dev->disc, e->component, dev->id, e->key);
    if (n < 0 || (size_t)n >= topic_size) {
        return ESP_ERR_INVALID_SIZE;
    }
    char buf[MQTT_HA_TOPIC_MAX];
    cJSON *o = cJSON_CreateObject();
    snprintf(buf, sizeof(buf), "%s_%s", dev->id, e->key);
    cJSON_AddStringToObject(o, "unique_id", buf);
    cJSON_AddStringToObject(o, "object_id", buf);
    cJSON_AddStringToObject(o, "name", e->name);
    cJSON_AddStringToObject(o, "icon", e->icon);
    add_topic(o, "availability_topic", dev, "status");
    add_topic(o, "state_topic", dev, "state");
    cJSON *d = cJSON_AddObjectToObject(o, "device");
    cJSON_AddItemToArray(cJSON_AddArrayToObject(d, "identifiers"), cJSON_CreateString(dev->id));
    cJSON_AddStringToObject(d, "name", dev->name);
    cJSON_AddStringToObject(d, "manufacturer", dev->vendor);
    cJSON_AddStringToObject(d, "model", dev->model);
    cJSON_AddStringToObject(d, "sw_version", dev->version);
    snprintf(buf, sizeof(buf), "http://%s.local/", dev->id);
    cJSON_AddStringToObject(d, "configuration_url", buf);
    if (e->kind != KIND_SENSOR) {
        snprintf(buf, sizeof(buf), "%s/set", e->key);
        add_topic(o, "command_topic", dev, buf);
    }
    switch (e->kind) {
        case KIND_LIGHT_DISPLAY:
        case KIND_LIGHT_BACKLIGHT: {
            bool disp = e->kind == KIND_LIGHT_DISPLAY;
            cJSON_AddStringToObject(o, "schema", "template");
            cJSON_AddStringToObject(o, "command_on_template",
                                    disp ? ON_TEMPLATE_DISPLAY : ON_TEMPLATE_BACKLIGHT);
            cJSON_AddStringToObject(o, "command_off_template", OFF_TEMPLATE);
            snprintf(buf, sizeof(buf), "{{ 'on' if value_json.%s.on else 'off' }}", e->key);
            cJSON_AddStringToObject(o, "state_template", buf);
            snprintf(buf, sizeof(buf), "{{ value_json.%s.brightness }}", e->key);
            cJSON_AddStringToObject(o, "brightness_template", buf);
            snprintf(buf, sizeof(buf), "{{ value_json.%s.effect }}", e->key);
            cJSON_AddStringToObject(o, "effect_template", buf);
            if (disp) {
                add_names(o, "effect_list", dev->faces, dev->face_count);
            } else {
                add_names(o, "effect_list", LED_EFFECTS, LED_EFFECT_COUNT);
                cJSON_AddStringToObject(o, "red_template", "{{ value_json.backlight.r }}");
                cJSON_AddStringToObject(o, "green_template", "{{ value_json.backlight.g }}");
                cJSON_AddStringToObject(o, "blue_template", "{{ value_json.backlight.b }}");
            }
            break;
        }
        case KIND_SELECT:
            add_names(o, "options", dev->faces, dev->face_count);
            cJSON_AddStringToObject(o, "value_template", "{{ value_json.face }}");
            break;
        case KIND_SWITCH:
            snprintf(buf, sizeof(buf), "{{ 'ON' if value_json.%s else 'OFF' }}", e->key);
            cJSON_AddStringToObject(o, "value_template", buf);
            cJSON_AddStringToObject(o, "entity_category", "config");
            break;
        case KIND_SENSOR:
            cJSON_AddStringToObject(o, "entity_category", "diagnostic");
            if (strcmp(e->key, "wifi_signal") == 0) {
                cJSON_AddStringToObject(o, "device_class", "signal_strength");
                cJSON_AddStringToObject(o, "unit_of_measurement", "dBm");
                cJSON_AddStringToObject(o, "state_class", "measurement");
                cJSON_AddStringToObject(o, "value_template", "{{ value_json.rssi }}");
            } else {
                cJSON_AddStringToObject(o, "device_class", "duration");
                cJSON_AddStringToObject(o, "unit_of_measurement", "s");
                cJSON_AddStringToObject(o, "value_template", "{{ value_json.uptime }}");
            }
            break;
    }
    *payload = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return *payload ? ESP_OK : ESP_ERR_NO_MEM;
}

/** Brightness settings of the current period, as the on-device menu uses them. */
static const char *bright_key(bool display, bool night)
{
    if (night) {
        return display ? "night.bright" : "night.led";
    }
    return display ? "disp.bright" : "led.bright";
}

// Entities of EleksTubeHAX v1 (src/MQTT_client_ips.cpp): component and topic name
static const char *const V1_ENTITIES[][2] = {
    {"light", "main"},
    {"light", "back"},
    {"switch", "use_twelve_hours"},
    {"switch", "blank_zero_hours"},
    {"number", "pulse_bpm"},
    {"number", "breath_bpm"},
    {"number", "rainbow_duration"},
    // later v1 versions ("extras")
    {"switch", "tz_auto"},
    {"number", "tz_offset"},
    {"switch", "night_dimming"},
    {"number", "night_start"},
    {"number", "day_start"},
    {"number", "night_screen"},
    {"number", "night_backlight"},
};
#define V1_ENTITY_COUNT (sizeof(V1_ENTITIES) / sizeof(V1_ENTITIES[0]))

size_t mqtt_ha_v1_topic_count(void)
{
    return V1_ENTITY_COUNT + 1; // + the v1 status topic
}

bool mqtt_ha_v1_topic(const mqtt_ha_device_t *dev, size_t index, char *topic, size_t size)
{
    int n;
    if (index < V1_ENTITY_COUNT) {
        if (!dev->disc[0]) {
            return false; // no discovery: nothing of v1's to remove there either
        }
        // the filter ends in '#': v1 cut topics to 63 characters (".../config" became ".../confi")
        n = snprintf(topic, size, "%s/%s/%s/%s/%s", dev->disc, V1_ENTITIES[index][0], dev->id,
                     V1_ENTITIES[index][1], strcmp(dev->id, "+") == 0 ? "#" : "config");
    } else if (index == V1_ENTITY_COUNT) {
        n = snprintf(topic, size, "elekstubehax/%s/status", dev->id);
    } else {
        return false;
    }
    return n > 0 && (size_t)n < size;
}

/** True if [s, s + len) starts with `prefix`; advances s and len past it. */
static bool eat(const char **s, size_t *len, const char *prefix)
{
    size_t n = strlen(prefix);
    if (*len < n || memcmp(*s, prefix, n) != 0) {
        return false;
    }
    *s += n;
    *len -= n;
    return true;
}

/** A v1 node id of this clock: "<something>-<mac suffix of dev->id>", no '/' in it. */
static bool v1_node_of(const mqtt_ha_device_t *dev, const char *node, size_t len)
{
    const char *suffix = strrchr(dev->id, '-');
    if (!suffix || len <= strlen(suffix) || memchr(node, '/', len)) {
        return false;
    }
    size_t n = strlen(suffix);
    return memcmp(node + len - n, suffix, n) == 0;
}

/** Matches `topic` against "<head><node><tail>" with a v1 node id of this clock. */
static bool v1_pattern(const mqtt_ha_device_t *dev, const char *topic, size_t len, const char *head,
                       const char *tail)
{
    size_t t = strlen(tail);
    if (!eat(&topic, &len, head) || len <= t || memcmp(topic + len - t, tail, t) != 0) {
        return false;
    }
    return v1_node_of(dev, topic, len - t);
}

/** "<head><node>/<name>/<config or a cut-off start of it>" with a v1 node id of this clock. */
static bool v1_entity(const mqtt_ha_device_t *dev, const char *topic, size_t len, const char *head,
                      const char *name)
{
    if (!eat(&topic, &len, head)) {
        return false;
    }
    const char *slash = memchr(topic, '/', len);
    if (!slash || !v1_node_of(dev, topic, (size_t)(slash - topic))) {
        return false;
    }
    len -= (size_t)(slash - topic) + 1;
    topic = slash + 1;
    if (!eat(&topic, &len, name) || !eat(&topic, &len, "/")) {
        return false;
    }
    return len > 0 && len <= 6 && memcmp(topic, "config", len) == 0;
}

bool mqtt_ha_v1_match(const mqtt_ha_device_t *dev, const char *topic, size_t len)
{
    char head[MQTT_HA_TOPIC_MAX];
    for (size_t i = 0; i < V1_ENTITY_COUNT && dev->disc[0]; i++) {
        snprintf(head, sizeof(head), "%s/%s/", dev->disc, V1_ENTITIES[i][0]);
        if (v1_entity(dev, topic, len, head, V1_ENTITIES[i][1])) {
            return true;
        }
    }
    return v1_pattern(dev, topic, len, "elekstubehax/", "/status");
}

char *mqtt_ha_state_json(const mqtt_ha_live_t *live)
{
    char face[CFG_STR_MAX] = "";
    cfg_get_str("clock.face", face, sizeof(face));
    cJSON *o = cJSON_CreateObject();
    cJSON *d = cJSON_AddObjectToObject(o, "display");
    int32_t bright = get_int(bright_key(true, live->night));
    cJSON_AddBoolToObject(d, "on", bright > 0);
    cJSON_AddNumberToObject(d, "brightness", bright);
    cJSON_AddStringToObject(d, "effect", face);
    cJSON *b = cJSON_AddObjectToObject(o, "backlight");
    int32_t mode = get_int("led.mode");
    uint32_t color = (uint32_t)get_int("led.color");
    cJSON_AddBoolToObject(b, "on", mode > 0);
    cJSON_AddNumberToObject(b, "brightness", get_int(bright_key(false, live->night)));
    cJSON_AddStringToObject(
        b, "effect", mode >= 1 && mode <= (int32_t)LED_EFFECT_COUNT ? LED_EFFECTS[mode - 1] : "");
    cJSON_AddNumberToObject(b, "r", (color >> 16) & 0xFF);
    cJSON_AddNumberToObject(b, "g", (color >> 8) & 0xFF);
    cJSON_AddNumberToObject(b, "b", color & 0xFF);
    cJSON_AddStringToObject(o, "face", face);
    cJSON_AddBoolToObject(o, "twelve_hour", get_int("clock.24h") == 0);
    cJSON_AddBoolToObject(o, "leading_zero", get_int("clock.lead0") != 0);
    cJSON_AddBoolToObject(o, "night_mode", get_int("night.on") != 0);
    cJSON_AddNumberToObject(o, "rssi", live->rssi);
    cJSON_AddNumberToObject(o, "uptime", (double)live->uptime);
    char *text = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return text;
}

bool mqtt_ha_command_entity(const char *base, const char *id, const char *topic, size_t len,
                            char *entity, size_t entity_size)
{
    size_t bl = strlen(base), il = strlen(id);
    if (len < bl + il + 2 + 4 || memcmp(topic, base, bl) != 0 || topic[bl] != '/' ||
        memcmp(topic + bl + 1, id, il) != 0 || topic[bl + 1 + il] != '/' ||
        memcmp(topic + len - 4, "/set", 4) != 0) {
        return false;
    }
    const char *start = topic + bl + il + 2;
    size_t n = (size_t)(topic + len - 4 - start);
    if (n == 0 || n >= entity_size || memchr(start, '/', n)) {
        return false;
    }
    memcpy(entity, start, n);
    entity[n] = '\0';
    return true;
}

static esp_err_t parse_switch(const char *payload, size_t len, bool *on)
{
    if (len == 2 && strncmp(payload, "ON", 2) == 0) {
        *on = true;
    } else if (len == 3 && strncmp(payload, "OFF", 3) == 0) {
        *on = false;
    } else {
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

static int clamp_byte(double v)
{
    return v < 0 ? 0 : v > 255 ? 255 : (int)v;
}

/** {"state":"on"|"off","brightness":n,"effect":"x","r":..,"g":..,"b":..} of a template light. */
static esp_err_t light_command(bool display, const char *payload, size_t len, bool night,
                               mqtt_ha_memory_t *mem, cJSON *patch)
{
    const char *key = bright_key(display, night);
    cJSON *cmd = cJSON_ParseWithLength(payload, len);
    const char *state = cJSON_GetStringValue(cJSON_GetObjectItem(cmd, "state"));
    if (!state || (strcmp(state, "on") != 0 && strcmp(state, "off") != 0)) {
        cJSON_Delete(cmd);
        return ESP_ERR_INVALID_ARG;
    }
    bool on = strcmp(state, "on") == 0;
    cJSON *bright = cJSON_GetObjectItem(cmd, "brightness");
    const char *effect = cJSON_GetStringValue(cJSON_GetObjectItem(cmd, "effect"));
    esp_err_t err = ESP_OK;
    if (display) {
        int32_t now = get_int(key);
        if (!on) {
            if (now > 0) {
                mem->display_bright = now;
            }
            cJSON_AddNumberToObject(patch, key, 0);
        } else if (cJSON_IsNumber(bright)) {
            int b = clamp_byte(bright->valuedouble);
            cJSON_AddNumberToObject(patch, key, b ? b : 1);
        } else if (now == 0) {
            cJSON_AddNumberToObject(patch, key,
                                    mem->display_bright > 0 ? mem->display_bright : 255);
        }
        if (on && effect) {
            cJSON_AddStringToObject(patch, "clock.face", effect);
        }
    } else {
        int32_t mode = get_int("led.mode");
        if (!on) {
            if (mode > 0) {
                mem->led_mode = mode;
            }
            cJSON_AddNumberToObject(patch, "led.mode", 0);
        } else {
            int32_t want = mode > 0 ? mode : (mem->led_mode > 0 ? mem->led_mode : 1);
            if (effect) {
                want = 0;
                for (size_t i = 0; i < LED_EFFECT_COUNT; i++) {
                    if (strcmp(effect, LED_EFFECTS[i]) == 0) {
                        want = (int32_t)i + 1;
                    }
                }
                if (!want) {
                    err = ESP_ERR_INVALID_ARG;
                }
            }
            if (want != mode) {
                cJSON_AddNumberToObject(patch, "led.mode", want);
            }
            if (cJSON_IsNumber(bright)) {
                cJSON_AddNumberToObject(patch, key, clamp_byte(bright->valuedouble));
            }
            cJSON *r = cJSON_GetObjectItem(cmd, "r"), *g = cJSON_GetObjectItem(cmd, "g"),
                  *b = cJSON_GetObjectItem(cmd, "b");
            if (cJSON_IsNumber(r) && cJSON_IsNumber(g) && cJSON_IsNumber(b)) {
                cJSON_AddNumberToObject(patch, "led.color",
                                        clamp_byte(r->valuedouble) << 16 |
                                            clamp_byte(g->valuedouble) << 8 |
                                            clamp_byte(b->valuedouble));
            }
        }
    }
    cJSON_Delete(cmd);
    return err;
}

esp_err_t mqtt_ha_command(const char *entity, const char *payload, size_t len, bool night,
                          mqtt_ha_memory_t *mem, char **patch)
{
    *patch = NULL;
    cJSON *p = cJSON_CreateObject();
    esp_err_t err = ESP_OK;
    bool on = false;
    if (strcmp(entity, "display") == 0 || strcmp(entity, "backlight") == 0) {
        err = light_command(entity[0] == 'd', payload, len, night, mem, p);
    } else if (strcmp(entity, "face") == 0) {
        char name[CFG_STR_MAX];
        if (len == 0 || len >= sizeof(name)) {
            err = ESP_ERR_INVALID_ARG;
        } else {
            memcpy(name, payload, len);
            name[len] = '\0';
            cJSON_AddStringToObject(p, "clock.face", name);
        }
    } else if (strcmp(entity, "twelve_hour") == 0) {
        err = parse_switch(payload, len, &on);
        cJSON_AddBoolToObject(p, "clock.24h", !on);
    } else if (strcmp(entity, "leading_zero") == 0) {
        err = parse_switch(payload, len, &on);
        cJSON_AddBoolToObject(p, "clock.lead0", on);
    } else if (strcmp(entity, "night_mode") == 0) {
        err = parse_switch(payload, len, &on);
        cJSON_AddBoolToObject(p, "night.on", on);
    } else {
        err = ESP_ERR_NOT_FOUND;
    }
    if (err == ESP_OK) {
        *patch = cJSON_PrintUnformatted(p);
        err = *patch ? ESP_OK : ESP_ERR_NO_MEM;
    }
    cJSON_Delete(p);
    return err;
}
