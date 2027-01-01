// SPDX-License-Identifier: GPL-3.0-or-later
// Pure part of MQTT / Home Assistant (Phase 6): discovery, state JSON, commands -> settings patch.

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bl_colors.h"
#include "cJSON.h"
#include "config.h"
#include "mqtt_ha.h"

typedef enum {
    KIND_LIGHT_DISPLAY,
    KIND_LIGHT_BACKLIGHT,
    KIND_LIGHT_STRIPE,
    KIND_SELECT,
    KIND_SWITCH, // bool setting `cfg` (inverted with `factor` < 0)
    KIND_NUMBER, // int setting `cfg`, shown as cfg / factor
    KIND_TIME,   // minutes after midnight `cfg`, shown as "HH:MM" (HA text entity)
    KIND_TEXT,   // string setting `cfg`
    KIND_EFFECT, // backlight effect `cfg` at night (select)
    KIND_CHOICE, // int setting `cfg`, 0 is the first of `names` (select)
    KIND_COLOR,  // colour setting `cfg`, one of BL_COLOR_NAMES (select)
    KIND_BUTTON, // an action (mqtt_ha_action())
    KIND_UPDATE, // firmware: installed / latest version, install (mqtt_ha_action())
    KIND_SENSOR
} kind_t;

typedef enum { NEED_NONE, NEED_HWDIM, NEED_STRIPE } need_t;

typedef struct {
    const char *key; // entity id, part of topics and unique_id (never one of v1's names, D-031)
    const char *component;
    kind_t kind;
    const char *name;
    const char *icon;
    const char *cfg;       // setting behind a switch, number, time or text
    double min, max, step; // numbers: range in Home Assistant units
    double factor;         // numbers: setting = HA value * factor; switches: < 0 inverts
    const char *unit;
    const char *const *names; // options of KIND_CHOICE
    size_t name_count;
    need_t need;
    bool night; // was on a device of its own for a while (D-037)
} entity_t;

#define E(k, comp, kd, n, i)     .key = k, .component = comp, .kind = kd, .name = n, .icon = i
#define NUM(c, lo, hi, st, f, u) .cfg = c, .min = lo, .max = hi, .step = st, .factor = f, .unit = u
// percent in Home Assistant, 0..255 in the settings
#define PERCENT(c) NUM(c, 0, 100, 1, 2.55, "%")

#define CHOICE(c, n) .cfg = c, .names = n, .name_count = sizeof(n) / sizeof((n)[0])

// as in the on-device menu (main/ui.c)
static const char *const CLOCK_LAYOUTS[] = {"With seconds", "HH:MM left", "HH:MM right"};
static const char *const DATE_MODES[] = {"Off", "Alternating", "Date only"};
static const char *const DATE_FORMATS[] = {"Day month year", "Month day year", "Year month day"};

// Home Assistant sorts by name: what belongs together starts with the same words (D-038).
static const entity_t ENTITIES[] = {
    {E("display", "light", KIND_LIGHT_DISPLAY, "Display", "mdi:clock-digital")},
    {E("backlight", "light", KIND_LIGHT_BACKLIGHT, "Backlight", "mdi:television-ambient-light")},
    {E("face", "select", KIND_SELECT, "Clock face", "mdi:palette")},
    {E("format_24h", "switch", KIND_SWITCH, "Clock 24-hour format", "mdi:timeline-clock"),
     .cfg = "clock.24h", .factor = 1},
    {E("leading_zero", "switch", KIND_SWITCH, "Clock leading zero", "mdi:numeric-0-box-outline"),
     .cfg = "clock.lead0", .factor = 1},
    {E("clock_digits", "select", KIND_CHOICE, "Clock digits", "mdi:clock-outline"),
     CHOICE("clock.digits", CLOCK_LAYOUTS)},
    {E("colon_blink", "switch", KIND_SWITCH, "Clock colon blinks", "mdi:dots-vertical"),
     .cfg = "clock.blink", .factor = 1},
    {E("am_pm", "switch", KIND_SWITCH, "Clock AM/PM", "mdi:hours-12"), .cfg = "clock.ampm",
     .factor = 1},
    {E("date", "select", KIND_CHOICE, "Clock date", "mdi:calendar"),
     CHOICE("date.mode", DATE_MODES)},
    {E("date_every", "number", KIND_NUMBER, "Clock date every", "mdi:calendar-sync"),
     NUM("date.every", 10, 3600, 1, 1, "s")},
    {E("date_secs", "number", KIND_NUMBER, "Clock date for", "mdi:calendar-clock"),
     NUM("date.secs", 1, 60, 1, 1, "s")},
    {E("date_format", "select", KIND_CHOICE, "Clock date format", "mdi:calendar-text"),
     CHOICE("date.format", DATE_FORMATS)},
    {E("wifi_signal", "sensor", KIND_SENSOR, "WiFi signal", "mdi:wifi")},
    {E("uptime", "sensor", KIND_SENSOR, "Uptime", "mdi:timer-outline")},
    // night mode
    {E("night_mode", "switch", KIND_SWITCH, "Night mode", "mdi:weather-night"), .cfg = "night.on",
     .factor = 1, .night = true},
    {E("night_from", "text", KIND_TIME, "Night mode from", "mdi:weather-sunset-down"),
     .cfg = "night.start", .night = true},
    {E("night_to", "text", KIND_TIME, "Night mode until", "mdi:weather-sunset-up"),
     .cfg = "night.end", .night = true},
    {E("night_display", "number", KIND_NUMBER, "Night mode display brightness", "mdi:brightness-4"),
     PERCENT("night.bright"), .night = true},
    {E("night_leds", "number", KIND_NUMBER, "Night mode backlight brightness", "mdi:brightness-4"),
     PERCENT("night.led"), .night = true},
    {E("night_effect", "select", KIND_EFFECT, "Night mode backlight effect", "mdi:auto-fix"),
     .cfg = "night.mode", .night = true},
    // backlight details
    {E("led_color2", "select", KIND_COLOR, "Backlight colour 2", "mdi:palette-outline"),
     .cfg = "led.color2"},
    {E("led_speed", "number", KIND_NUMBER, "Backlight effect speed", "mdi:speedometer"),
     NUM("led.speed", 10, 400, 10, 1, "%")},
    {E("led_reverse", "switch", KIND_SWITCH, "Backlight reverse direction", "mdi:arrow-left"),
     .cfg = "led.rev", .factor = 1},
    {E("led_chime", "switch", KIND_SWITCH, "Backlight hour chime", "mdi:bell-ring-outline"),
     .cfg = "led.chime", .factor = 1},
    // the LED stripe below the tubes
    {E("stripe", "light", KIND_LIGHT_STRIPE, "LED stripe", "mdi:led-strip-variant"),
     .need = NEED_STRIPE},
    {E("stripe_color2", "select", KIND_COLOR, "LED stripe colour 2", "mdi:palette-outline"),
     .cfg = "led2.color2", .need = NEED_STRIPE},
    {E("stripe_speed", "number", KIND_NUMBER, "LED stripe effect speed", "mdi:speedometer"),
     NUM("led2.speed", 10, 400, 10, 1, "%"), .need = NEED_STRIPE},
    {E("stripe_reverse", "switch", KIND_SWITCH, "LED stripe against the tubes",
       "mdi:swap-horizontal"),
     .cfg = "led2.rev", .factor = 1, .need = NEED_STRIPE},
    // hardware
    {E("hw_dimming", "switch", KIND_SWITCH, "Hardware dimming", "mdi:brightness-auto"),
     .cfg = "disp.hwdim", .factor = 1, .need = NEED_HWDIM},
    {E("time_zone", "text", KIND_TEXT, "Clock time zone", "mdi:map-clock"), .cfg = "time.tz"},
    // actions
    {E("restart", "button", KIND_BUTTON, "Restart", "mdi:restart")},
    {E("firmware", "update", KIND_UPDATE, "Firmware", "mdi:update")},
    // diagnostics
    {E("ip", "sensor", KIND_SENSOR, "IP address", "mdi:ip-network")},
    {E("storage_free", "sensor", KIND_SENSOR, "Free space for faces", "mdi:harddisk")},
};
#define ENTITY_COUNT (sizeof(ENTITIES) / sizeof(ENTITIES[0]))

// Entities of earlier v2 versions: their retained discovery topics are emptied
static const char *const RETIRED[][2] = {{"number", "led_pulse"},
                                         {"number", "led_breath"},
                                         {"number", "led_rainbow"},
                                         {"number", "led_count"},
                                         {"switch", "twelve_hour"}};
#define RETIRED_COUNT (sizeof(RETIRED) / sizeof(RETIRED[0]))

// led.mode 1..13; 0 is "off". The stripe also knows -1, the first name.
static const char *const STRIPE_EFFECTS[] = {
    "As the tubes", "Constant", "Rainbow",     "Pulse",  "Breath",  "Gradient", "Nixie glow",
    "Colour wave",  "Seconds",  "Digit flash", "Candle", "Sparkle", "Scanner",  "Duo scanner"};
#define STRIPE_EFFECT_COUNT (sizeof(STRIPE_EFFECTS) / sizeof(STRIPE_EFFECTS[0]))
#define LED_EFFECTS         (STRIPE_EFFECTS + 1)
#define LED_EFFECT_COUNT    (STRIPE_EFFECT_COUNT - 1)

static const char NIGHT_AS_DAY[] = "As by day", NIGHT_OFF[] = "Off";

// any colour that is not in BL_COLOR_VALUES, as in the on-device menu
static const char COLOR_CUSTOM[] = "Custom";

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

/** True if the address (without protocol) `url` of `len` bytes has the port of MQTT over TLS. */
static bool has_tls_port(const char *url, size_t len)
{
    static const char PORT[] = ":8883";
    const size_t n = sizeof(PORT) - 1;
    const char *path = memchr(url, '/', len);
    size_t host_len = path ? (size_t)(path - url) : len;
    return host_len > n && memcmp(url + host_len - n, PORT, n) == 0;
}

esp_err_t mqtt_ha_broker_url(const char *setting, char *out, size_t size)
{
    out[0] = '\0';
    while (isspace((unsigned char)*setting)) {
        setting++;
    }
    size_t len = strlen(setting);
    while (len && isspace((unsigned char)setting[len - 1])) {
        len--;
    }
    if (!len) {
        return ESP_OK;
    }
    const char *scheme = "";
    if (!strstr(setting, "://")) {
        scheme = has_tls_port(setting, len) ? "mqtts://" : "mqtt://";
    }
    if (strlen(scheme) + len >= size) {
        return ESP_ERR_INVALID_SIZE;
    }
    snprintf(out, size, "%s%.*s", scheme, (int)len, setting);
    return ESP_OK;
}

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
    return ENTITY_COUNT + RETIRED_COUNT;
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

bool mqtt_ha_moved(size_t index)
{
    return index < ENTITY_COUNT && ENTITIES[index].night;
}

esp_err_t mqtt_ha_discovery(const mqtt_ha_device_t *dev, size_t index, char *topic,
                            size_t topic_size, char **payload)
{
    *payload = NULL;
    if (index >= ENTITY_COUNT + RETIRED_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }
    const entity_t *e = index < ENTITY_COUNT ? &ENTITIES[index] : NULL;
    int n = snprintf(topic, topic_size, "%s/%s/%s/%s/config", dev->disc,
                     e ? e->component : RETIRED[index - ENTITY_COUNT][0], dev->id,
                     e ? e->key : RETIRED[index - ENTITY_COUNT][1]);
    if (n < 0 || (size_t)n >= topic_size) {
        return ESP_ERR_INVALID_SIZE;
    }
    if (!e || (e->need == NEED_HWDIM && !dev->hwdim) || (e->need == NEED_STRIPE && !dev->stripe)) {
        return ESP_ERR_NOT_SUPPORTED; // the caller empties the topic: no such entity here
    }
    char buf[MQTT_HA_TOPIC_MAX];
    cJSON *o = cJSON_CreateObject();
    snprintf(buf, sizeof(buf), "%s_%s", dev->id, e->key);
    cJSON_AddStringToObject(o, "unique_id", buf);
    cJSON_AddStringToObject(o, "object_id", buf);
    cJSON_AddStringToObject(o, "name", e->name);
    cJSON_AddStringToObject(o, "icon", e->icon);
    add_topic(o, "availability_topic", dev, "status");
    if (e->kind != KIND_BUTTON) { // a button has no state
        add_topic(o, "state_topic", dev, "state");
    }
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
        case KIND_LIGHT_BACKLIGHT:
        case KIND_LIGHT_STRIPE: {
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
                bool stripe = e->kind == KIND_LIGHT_STRIPE;
                add_names(o, "effect_list", stripe ? STRIPE_EFFECTS : LED_EFFECTS,
                          stripe ? STRIPE_EFFECT_COUNT : LED_EFFECT_COUNT);
                snprintf(buf, sizeof(buf), "{{ value_json.%s.r }}", e->key);
                cJSON_AddStringToObject(o, "red_template", buf);
                snprintf(buf, sizeof(buf), "{{ value_json.%s.g }}", e->key);
                cJSON_AddStringToObject(o, "green_template", buf);
                snprintf(buf, sizeof(buf), "{{ value_json.%s.b }}", e->key);
                cJSON_AddStringToObject(o, "blue_template", buf);
            }
            break;
        }
        case KIND_SELECT:
            add_names(o, "options", dev->faces, dev->face_count);
            cJSON_AddStringToObject(o, "value_template", "{{ value_json.face }}");
            break;
        case KIND_EFFECT: {
            cJSON *a = cJSON_AddArrayToObject(o, "options");
            cJSON_AddItemToArray(a, cJSON_CreateString(NIGHT_AS_DAY));
            cJSON_AddItemToArray(a, cJSON_CreateString(NIGHT_OFF));
            for (size_t i = 0; i < LED_EFFECT_COUNT; i++) {
                cJSON_AddItemToArray(a, cJSON_CreateString(LED_EFFECTS[i]));
            }
            snprintf(buf, sizeof(buf), "{{ value_json.%s }}", e->key);
            cJSON_AddStringToObject(o, "value_template", buf);
            cJSON_AddStringToObject(o, "entity_category", "config");
            break;
        }
        case KIND_CHOICE:
            add_names(o, "options", e->names, e->name_count);
            snprintf(buf, sizeof(buf), "{{ value_json.%s }}", e->key);
            cJSON_AddStringToObject(o, "value_template", buf);
            cJSON_AddStringToObject(o, "entity_category", "config");
            break;
        case KIND_COLOR: {
            cJSON *a = cJSON_AddArrayToObject(o, "options");
            for (size_t i = 0; i < BL_COLOR_COUNT; i++) {
                cJSON_AddItemToArray(a, cJSON_CreateString(BL_COLOR_NAMES[i]));
            }
            cJSON_AddItemToArray(a, cJSON_CreateString(COLOR_CUSTOM));
            snprintf(buf, sizeof(buf), "{{ value_json.%s }}", e->key);
            cJSON_AddStringToObject(o, "value_template", buf);
            cJSON_AddStringToObject(o, "entity_category", "config");
            break;
        }
        case KIND_SWITCH:
            snprintf(buf, sizeof(buf), "{{ 'ON' if value_json.%s else 'OFF' }}", e->key);
            cJSON_AddStringToObject(o, "value_template", buf);
            cJSON_AddStringToObject(o, "entity_category", "config");
            break;
        case KIND_NUMBER:
            snprintf(buf, sizeof(buf), "{{ value_json.%s }}", e->key);
            cJSON_AddStringToObject(o, "value_template", buf);
            cJSON_AddNumberToObject(o, "min", e->min);
            cJSON_AddNumberToObject(o, "max", e->max);
            cJSON_AddNumberToObject(o, "step", e->step);
            if (e->unit) {
                cJSON_AddStringToObject(o, "unit_of_measurement", e->unit);
            }
            cJSON_AddStringToObject(o, "mode", e->max - e->min > 20 ? "slider" : "box");
            cJSON_AddStringToObject(o, "entity_category", "config");
            break;
        case KIND_TIME:
        case KIND_TEXT:
            snprintf(buf, sizeof(buf), "{{ value_json.%s }}", e->key);
            cJSON_AddStringToObject(o, "value_template", buf);
            if (e->kind == KIND_TIME) {
                cJSON_AddNumberToObject(o, "min", 4);
                cJSON_AddNumberToObject(o, "max", 5);
                cJSON_AddStringToObject(o, "pattern", "^([01]?[0-9]|2[0-3]):[0-5][0-9]$");
            } else {
                cJSON_AddNumberToObject(o, "max", CFG_STR_MAX - 1);
            }
            cJSON_AddStringToObject(o, "entity_category", "config");
            break;
        case KIND_BUTTON:
            cJSON_AddStringToObject(o, "payload_press", "PRESS");
            cJSON_AddStringToObject(o, "device_class", "restart");
            cJSON_AddStringToObject(o, "entity_category", "config");
            break;
        case KIND_UPDATE:
            // a percentage (not null) also means "in progress"; Home Assistant refuses other keys
            cJSON_AddStringToObject(o, "value_template",
                                    "{{ {'installed_version': value_json.fw.installed, "
                                    "'latest_version': value_json.fw.latest, "
                                    "'update_percentage': value_json.fw.progress, "
                                    "'release_summary': 'Last attempt failed: ' ~ "
                                    "value_json.fw.error if value_json.fw.error else ''} "
                                    "| to_json }}");
            cJSON_AddStringToObject(o, "payload_install", "install");
            cJSON_AddStringToObject(o, "title", "EleksTubeHAX2");
            cJSON_AddStringToObject(o, "entity_category", "config");
            break;
        case KIND_SENSOR:
            cJSON_AddStringToObject(o, "entity_category", "diagnostic");
            if (strcmp(e->key, "wifi_signal") == 0) {
                cJSON_AddStringToObject(o, "device_class", "signal_strength");
                cJSON_AddStringToObject(o, "unit_of_measurement", "dBm");
                cJSON_AddStringToObject(o, "state_class", "measurement");
                cJSON_AddStringToObject(o, "value_template", "{{ value_json.rssi }}");
            } else if (strcmp(e->key, "uptime") == 0) {
                cJSON_AddStringToObject(o, "device_class", "duration");
                cJSON_AddStringToObject(o, "unit_of_measurement", "s");
                cJSON_AddStringToObject(o, "value_template", "{{ value_json.uptime }}");
            } else if (strcmp(e->key, "storage_free") == 0) {
                cJSON_AddStringToObject(o, "device_class", "data_size");
                cJSON_AddStringToObject(o, "unit_of_measurement", "kB");
                cJSON_AddStringToObject(o, "state_class", "measurement");
                cJSON_AddStringToObject(o, "value_template", "{{ value_json.storage_free }}");
            } else {
                snprintf(buf, sizeof(buf), "{{ value_json.%s }}", e->key);
                cJSON_AddStringToObject(o, "value_template", buf);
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

/** State of the backlight or the stripe: {"on", "brightness", "effect", "r", "g", "b"}. */
static void add_led_state(cJSON *o, const char *name, bool on, int32_t bright, const char *effect,
                          uint32_t color)
{
    cJSON *b = cJSON_AddObjectToObject(o, name);
    cJSON_AddBoolToObject(b, "on", on);
    cJSON_AddNumberToObject(b, "brightness", bright);
    cJSON_AddStringToObject(b, "effect", effect);
    cJSON_AddNumberToObject(b, "r", (color >> 16) & 0xFF);
    cJSON_AddNumberToObject(b, "g", (color >> 8) & 0xFF);
    cJSON_AddNumberToObject(b, "b", color & 0xFF);
}

/** Effect of a zone with the setting `mode` (led.mode, led2.mode) in the current period. */
static int32_t shown_mode(int32_t mode, bool night)
{
    int32_t at_night = get_int("night.mode");
    return mode > 0 && night && at_night >= 0 ? at_night : mode;
}

/** Name of led.mode / led2.mode `mode`, "" for off. */
static const char *effect_name(int32_t mode)
{
    return mode == -1                                       ? STRIPE_EFFECTS[0]
           : mode >= 1 && mode <= (int32_t)LED_EFFECT_COUNT ? LED_EFFECTS[mode - 1]
                                                            : "";
}

/** Effect number of a name in `names` (the first one is `first`); false if unknown. */
static bool find_effect(const char *name, const char *const *names, size_t n, int32_t first,
                        int32_t *mode)
{
    for (size_t i = 0; i < n; i++) {
        if (strcmp(name, names[i]) == 0) {
            *mode = first + (int32_t)i + (first < 0 && i > 0); // -1, 1, 2, ...
            return true;
        }
    }
    return false;
}

char *mqtt_ha_state_json(const mqtt_ha_live_t *live)
{
    char face[CFG_STR_MAX] = "";
    cfg_get_str("clock.face", face, sizeof(face));
    cJSON *o = cJSON_CreateObject();
    cJSON *d = cJSON_AddObjectToObject(o, "display");
    int32_t bright = get_int(bright_key(true, live->night));
    cJSON_AddBoolToObject(d, "on", bright > 0 && get_int("disp.on"));
    cJSON_AddNumberToObject(d, "brightness", bright);
    cJSON_AddStringToObject(d, "effect", face);
    int32_t mode = shown_mode(get_int("led.mode"), live->night);
    int32_t mode2 = shown_mode(get_int("led2.mode"), live->night);
    uint32_t color = (uint32_t)get_int("led.color");
    add_led_state(o, "backlight", mode > 0, get_int(bright_key(false, live->night)),
                  effect_name(mode), color);
    add_led_state(o, "stripe", mode2 > 0 || (mode2 < 0 && mode > 0), get_int("led2.bright"),
                  effect_name(mode2), mode2 < 0 ? color : (uint32_t)get_int("led2.color"));
    cJSON_AddStringToObject(o, "face", face);
    char text[CFG_STR_MAX];
    for (size_t i = 0; i < ENTITY_COUNT; i++) {
        const entity_t *e = &ENTITIES[i];
        switch (e->kind) {
            case KIND_SWITCH:
                cJSON_AddBoolToObject(o, e->key, (get_int(e->cfg) != 0) != (e->factor < 0));
                break;
            case KIND_NUMBER: {
                // rounded to the step, so 51 shows as 20 % and 8000 ms as 8 s
                double v = get_int(e->cfg) / e->factor;
                cJSON_AddNumberToObject(o, e->key, round(v / e->step) * e->step);
                break;
            }
            case KIND_TIME: {
                int32_t m = get_int(e->cfg);
                snprintf(text, sizeof(text), "%02d:%02d", (int)(m / 60), (int)(m % 60));
                cJSON_AddStringToObject(o, e->key, text);
                break;
            }
            case KIND_EFFECT: {
                int32_t m = get_int(e->cfg);
                cJSON_AddStringToObject(o, e->key,
                                        m < 0    ? NIGHT_AS_DAY
                                        : m == 0 ? NIGHT_OFF
                                                 : effect_name(m));
                break;
            }
            case KIND_CHOICE: { // the settings check the range
                size_t c = (size_t)get_int(e->cfg);
                cJSON_AddStringToObject(o, e->key, c < e->name_count ? e->names[c] : "");
                break;
            }
            case KIND_COLOR: {
                const char *name = COLOR_CUSTOM;
                for (size_t c = 0; c < BL_COLOR_COUNT; c++) {
                    name = BL_COLOR_VALUES[c] == get_int(e->cfg) ? BL_COLOR_NAMES[c] : name;
                }
                cJSON_AddStringToObject(o, e->key, name);
                break;
            }
            case KIND_TEXT:
                text[0] = '\0';
                cfg_get_str(e->cfg, text, sizeof(text));
                cJSON_AddStringToObject(o, e->key, text);
                break;
            default:
                break;
        }
    }
    cJSON_AddNumberToObject(o, "rssi", live->rssi);
    cJSON_AddNumberToObject(o, "uptime", (double)live->uptime);
    cJSON_AddStringToObject(o, "ip", live->ip ? live->ip : "");
    cJSON_AddNumberToObject(o, "storage_free", (double)live->storage_free_kb);
    cJSON *fw = cJSON_AddObjectToObject(o, "fw");
    const char *installed = live->version ? live->version : "";
    cJSON_AddStringToObject(fw, "installed", installed);
    // unknown (not checked yet): the running version, so Home Assistant shows no update
    cJSON_AddStringToObject(fw, "latest",
                            live->latest && live->latest[0] ? live->latest : installed);
    if (live->installing) {
        cJSON_AddNumberToObject(fw, "progress", live->progress);
    } else {
        cJSON_AddNullToObject(fw, "progress");
    }
    cJSON_AddStringToObject(fw, "error", live->fw_error ? live->fw_error : "");
    char *json = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return json;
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

static const entity_t *find_entity(const char *key)
{
    for (size_t i = 0; i < ENTITY_COUNT; i++) {
        if (strcmp(ENTITIES[i].key, key) == 0) {
            return &ENTITIES[i];
        }
    }
    return NULL;
}

/** A plain decimal number ("42", "0.5", "-3"); no trailing garbage, finite. */
static esp_err_t parse_number(const char *payload, size_t len, double *v)
{
    char buf[24];
    if (len == 0 || len >= sizeof(buf)) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(buf, payload, len);
    buf[len] = '\0';
    char *end;
    *v = strtod(buf, &end);
    return *end == '\0' && isfinite(*v) ? ESP_OK : ESP_ERR_INVALID_ARG;
}

/** "H:MM" or "HH:MM" to minutes after midnight. */
static esp_err_t parse_time(const char *payload, size_t len, int *minutes)
{
    int h = 0, m = 0;
    size_t i = 0;
    for (; i < len && i < 2 && isdigit((unsigned char)payload[i]); i++) {
        h = h * 10 + (payload[i] - '0');
    }
    if (i == 0 || i + 3 != len || payload[i] != ':' || !isdigit((unsigned char)payload[i + 1]) ||
        !isdigit((unsigned char)payload[i + 2])) {
        return ESP_ERR_INVALID_ARG;
    }
    m = (payload[i + 1] - '0') * 10 + (payload[i + 2] - '0');
    if (h > 23 || m > 59) {
        return ESP_ERR_INVALID_ARG;
    }
    *minutes = h * 60 + m;
    return ESP_OK;
}

mqtt_ha_action_t mqtt_ha_action(const char *entity, const char *payload, size_t len)
{
    if (strcmp(entity, "restart") == 0 && len == 5 && memcmp(payload, "PRESS", 5) == 0) {
        return MQTT_HA_RESTART;
    }
    if (strcmp(entity, "firmware") == 0 && len == 7 && memcmp(payload, "install", 7) == 0) {
        return MQTT_HA_INSTALL;
    }
    return MQTT_HA_NO_ACTION;
}

static int clamp_byte(double v)
{
    return v < 0 ? 0 : v > 255 ? 255 : (int)v;
}

/** Adds "r", "g", "b" of a light command as colour setting `key`; false if there is no colour. */
static bool add_color(const cJSON *cmd, const char *key, cJSON *patch)
{
    cJSON *r = cJSON_GetObjectItem(cmd, "r"), *g = cJSON_GetObjectItem(cmd, "g"),
          *b = cJSON_GetObjectItem(cmd, "b");
    if (!cJSON_IsNumber(r) || !cJSON_IsNumber(g) || !cJSON_IsNumber(b)) {
        return false;
    }
    cJSON_AddNumberToObject(patch, key,
                            clamp_byte(r->valuedouble) << 16 | clamp_byte(g->valuedouble) << 8 |
                                clamp_byte(b->valuedouble));
    return true;
}

static void display_command(const cJSON *cmd, bool on, bool night, cJSON *patch)
{
    const char *key = bright_key(true, night);
    cJSON *bright = cJSON_GetObjectItem(cmd, "brightness");
    const char *effect = cJSON_GetStringValue(cJSON_GetObjectItem(cmd, "effect"));
    cJSON_AddBoolToObject(patch, "disp.on", on);
    if (!on) {
        return;
    }
    if (cJSON_IsNumber(bright)) {
        int b = clamp_byte(bright->valuedouble);
        cJSON_AddNumberToObject(patch, key, b ? b : 1);
    } else if (get_int(key) == 0) { // "on" must show something
        cJSON_AddNumberToObject(patch, key, night ? 51 : 255);
    }
    if (effect) {
        cJSON_AddStringToObject(patch, "clock.face", effect);
    }
}

static esp_err_t backlight_command(const cJSON *cmd, bool on, bool night, mqtt_ha_memory_t *mem,
                                   cJSON *patch)
{
    cJSON *bright = cJSON_GetObjectItem(cmd, "brightness");
    const char *effect = cJSON_GetStringValue(cJSON_GetObjectItem(cmd, "effect"));
    int32_t mode = get_int("led.mode");
    if (!on) {
        if (mode > 0) {
            mem->led_mode = mode;
        }
        cJSON_AddNumberToObject(patch, "led.mode", 0);
        return ESP_OK;
    }
    int32_t want = mode > 0 ? mode : (mem->led_mode > 0 ? mem->led_mode : 1);
    int32_t last = get_int("led.last");
    if (mode == 0 && last > 0) { // switched off by the button on the clock
        want = last;
        cJSON_AddNumberToObject(patch, "led.last", 0);
    }
    int32_t at_night = night ? get_int("night.mode") : -1, pick = 0;
    if (effect && !find_effect(effect, LED_EFFECTS, LED_EFFECT_COUNT, 1, &pick)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (at_night >= 0) { // the night has an effect of its own: change that one, as the menu does
        if (pick || at_night == 0) {
            cJSON_AddNumberToObject(patch, "night.mode", pick ? pick : -1);
        }
    } else if (pick) {
        want = pick;
    }
    if (want != mode) {
        cJSON_AddNumberToObject(patch, "led.mode", want);
    }
    if (cJSON_IsNumber(bright)) {
        cJSON_AddNumberToObject(patch, bright_key(false, night), clamp_byte(bright->valuedouble));
    }
    add_color(cmd, "led.color", patch);
    return ESP_OK;
}

/** An option of the selects KIND_EFFECT, KIND_CHOICE and KIND_COLOR as setting value. */
static esp_err_t parse_option(const entity_t *e, const char *payload, size_t len, int32_t *v)
{
    char name[24];
    if (len == 0 || len >= sizeof(name)) {
        return ESP_ERR_INVALID_ARG;
    }
    memcpy(name, payload, len);
    name[len] = '\0';
    if (e->kind == KIND_EFFECT) {
        if (strcmp(name, NIGHT_AS_DAY) == 0 || strcmp(name, NIGHT_OFF) == 0) {
            *v = strcmp(name, NIGHT_OFF) == 0 ? 0 : -1;
            return ESP_OK;
        }
        return find_effect(name, LED_EFFECTS, LED_EFFECT_COUNT, 1, v) ? ESP_OK
                                                                      : ESP_ERR_INVALID_ARG;
    }
    if (e->kind == KIND_CHOICE) {
        for (size_t i = 0; i < e->name_count; i++) {
            if (strcmp(name, e->names[i]) == 0) {
                *v = (int32_t)i;
                return ESP_OK;
            }
        }
        return ESP_ERR_INVALID_ARG;
    }
    for (size_t i = 0; i < BL_COLOR_COUNT; i++) {
        if (strcmp(name, BL_COLOR_NAMES[i]) == 0) {
            *v = BL_COLOR_VALUES[i];
            return ESP_OK;
        }
    }
    return ESP_ERR_INVALID_ARG; // also "Custom": it names no colour
}

static esp_err_t stripe_command(const cJSON *cmd, bool on, mqtt_ha_memory_t *mem, cJSON *patch)
{
    cJSON *bright = cJSON_GetObjectItem(cmd, "brightness");
    const char *effect = cJSON_GetStringValue(cJSON_GetObjectItem(cmd, "effect"));
    int32_t mode = get_int("led2.mode"), tubes = get_int("led.mode");
    if (!on) {
        if (mode != 0) {
            mem->led2_mode = mode;
        }
        cJSON_AddNumberToObject(patch, "led2.mode", 0);
        return ESP_OK;
    }
    int32_t want = mode ? mode : mem->led2_mode;
    if (effect && !find_effect(effect, STRIPE_EFFECTS, STRIPE_EFFECT_COUNT, -1, &want)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!effect && want <= 0 && tubes == 0) {
        want = 1; // "as the tubes" would stay dark
    }
    if (add_color(cmd, "led2.color", patch) && want < 0) {
        want = tubes > 0 ? tubes : 1; // a colour of its own: the same effect, but its own
    }
    if (want != mode) {
        cJSON_AddNumberToObject(patch, "led2.mode", want);
    }
    if (cJSON_IsNumber(bright)) {
        cJSON_AddNumberToObject(patch, "led2.bright", clamp_byte(bright->valuedouble));
    }
    return ESP_OK;
}

/** {"state":"on"|"off","brightness":n,"effect":"x","r":..,"g":..,"b":..} of a template light. */
static esp_err_t light_command(const char *entity, const char *payload, size_t len, bool night,
                               mqtt_ha_memory_t *mem, cJSON *patch)
{
    cJSON *cmd = cJSON_ParseWithLength(payload, len);
    const char *state = cJSON_GetStringValue(cJSON_GetObjectItem(cmd, "state"));
    esp_err_t err = ESP_OK;
    if (!state || (strcmp(state, "on") != 0 && strcmp(state, "off") != 0)) {
        err = ESP_ERR_INVALID_ARG;
    } else {
        bool on = strcmp(state, "on") == 0;
        if (strcmp(entity, "display") == 0) {
            display_command(cmd, on, night, patch);
        } else if (strcmp(entity, "backlight") == 0) {
            err = backlight_command(cmd, on, night, mem, patch);
        } else {
            err = stripe_command(cmd, on, mem, patch);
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
    if (strcmp(entity, "display") == 0 || strcmp(entity, "backlight") == 0 ||
        strcmp(entity, "stripe") == 0) {
        err = light_command(entity, payload, len, night, mem, p);
    } else if (strcmp(entity, "face") == 0) {
        char name[CFG_STR_MAX];
        if (len == 0 || len >= sizeof(name)) {
            err = ESP_ERR_INVALID_ARG;
        } else {
            memcpy(name, payload, len);
            name[len] = '\0';
            cJSON_AddStringToObject(p, "clock.face", name);
        }
    } else {
        const entity_t *e = find_entity(entity);
        if (!e) {
            err = ESP_ERR_NOT_FOUND;
        } else if (e->kind == KIND_SWITCH) {
            err = parse_switch(payload, len, &on);
            cJSON_AddBoolToObject(p, e->cfg, on != (e->factor < 0));
        } else if (e->kind == KIND_NUMBER) {
            double v = 0;
            err = parse_number(payload, len, &v);
            // the settings check the range (api_config_patch)
            cJSON_AddNumberToObject(p, e->cfg, round(v * e->factor));
        } else if (e->kind == KIND_EFFECT || e->kind == KIND_CHOICE || e->kind == KIND_COLOR) {
            int32_t v = 0;
            err = parse_option(e, payload, len, &v);
            cJSON_AddNumberToObject(p, e->cfg, v);
        } else if (e->kind == KIND_TIME) {
            int minutes = 0;
            err = parse_time(payload, len, &minutes);
            cJSON_AddNumberToObject(p, e->cfg, minutes);
        } else if (e->kind == KIND_TEXT) {
            char text[CFG_STR_MAX];
            if (len >= sizeof(text)) {
                err = ESP_ERR_INVALID_ARG;
            } else {
                memcpy(text, payload, len);
                text[len] = '\0';
                cJSON_AddStringToObject(p, e->cfg, text);
            }
        } else {
            err = ESP_ERR_NOT_FOUND; // actions: mqtt_ha_action()
        }
    }
    if (err == ESP_OK) {
        *patch = cJSON_PrintUnformatted(p);
        err = *patch ? ESP_OK : ESP_ERR_NO_MEM;
    }
    cJSON_Delete(p);
    return err;
}
