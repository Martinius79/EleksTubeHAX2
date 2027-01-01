// SPDX-License-Identifier: GPL-3.0-or-later
// MQTT and Home Assistant (Phase 6, D-028): discovery messages, one JSON state topic per clock,
// commands turned into a settings patch that goes through the same code as REST PATCH
// /api/config (api_config_patch), so MQTT has no logic of its own.
//
// Topics (<base> = mqtt.base, default elekstubehax2; <id> = host name, e.g. ipstube-a1b2c3):
//   <base>/<id>/status        "online" / "offline" (retained, last will)
//   <base>/<id>/state         JSON with every entity's value (retained)
//   <base>/<id>/<entity>/set  commands
//   <disc>/<component>/<id>/<entity>/config   Home Assistant discovery (retained)

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MQTT_HA_TOPIC_MAX 128
#define MQTT_HA_URL_MAX   72 // mqtt.url (63 characters) with "mqtts://" in front

typedef struct {
    const char *id;           // host name, unique per clock
    const char *name;         // device name shown in Home Assistant (mqtt_ha_device_name())
    const char *vendor;       // board vendor (manufacturer in Home Assistant)
    const char *model;        // board name
    const char *version;      // firmware version
    const char *base;         // mqtt.base
    const char *disc;         // mqtt.disc (discovery prefix)
    const char *const *faces; // available clock faces (select options, display effects)
    size_t face_count;
    bool hwdim;  // the dimming part may be missing ("Hardware dimming" entity, IPSTube Gen1)
    bool stripe; // the clock has an LED stripe below the tubes (its light, speed and direction)
} mqtt_ha_device_t;

/** Live values that are no settings. */
typedef struct {
    int rssi;       // dBm, 0 if not connected
    int64_t uptime; // seconds
    bool night;     // night levels apply now (the lights show and set night.bright / night.led)
    const char *ip; // "" or NULL while not connected
    int64_t storage_free_kb; // free space for faces
    const char *version;     // running firmware
    const char *latest;      // newest release, "" or NULL if not known (no update offered)
    bool installing;         // an update is being installed ...
    int progress;            // ... percent of the download
    const char *fw_error;    // why the last check or install failed, "" or NULL if it did not
} mqtt_ha_live_t;

/** What "on" restores after "off" (kept in RAM). */
typedef struct {
    int32_t led_mode;  // led.mode before the backlight was switched off
    int32_t led2_mode; // led2.mode before the LED stripe was switched off
} mqtt_ha_memory_t;

#define MQTT_HA_MEMORY_INIT {.led_mode = 1, .led2_mode = -1}

// --- pure (host-tested) ----------------------------------------------------------------------

/**
 * Broker address for the MQTT client from the setting mqtt.url: without the spaces around it, and
 * with "mqtt://" in front if it names no protocol ("mqtts://" if its port is 8883, the one for
 * MQTT over TLS). Empty if there is no address. ESP_ERR_INVALID_SIZE (out is empty): too long.
 */
esp_err_t mqtt_ha_broker_url(const char *setting, char *out, size_t size);

/**
 * Device name shown in Home Assistant: `dev_name` (setting dev.name) if set, otherwise as in v1
 * the board model with the host name's MAC part, e.g. "IPSTube Tube Clock (A1B2C3)".
 */
void mqtt_ha_device_name(const char *dev_name, const char *model, const char *id, char *out,
                         size_t size);

/** Number of discovery messages: one per entity, also those of earlier versions (to empty). */
size_t mqtt_ha_entity_count(void);

/**
 * Discovery message `index` (0 .. mqtt_ha_entity_count() - 1): topic and a malloc'd JSON payload
 * (free() it). ESP_ERR_INVALID_SIZE if the topic does not fit. ESP_ERR_NOT_SUPPORTED (topic set,
 * no payload): the entity does not exist on this board; publish an empty retained message there,
 * so Home Assistant removes it.
 */
esp_err_t mqtt_ha_discovery(const mqtt_ha_device_t *dev, size_t index, char *topic,
                            size_t topic_size, char **payload);

/**
 * True if entity `index` was on a night mode device of its own (D-037, development versions only)
 * and is back on the clock (D-038). Home Assistant does not move a known entity: once, its topic
 * has to be emptied before the new discovery message.
 */
bool mqtt_ha_moved(size_t index);

/**
 * Retained topics v1 left on the broker (its discovery messages and status, v1 base
 * "elekstubehax"), topic `index` (0 .. mqtt_ha_v1_topic_count() - 1) for the node id
 * `dev->id`; false if it does not fit or `index` is too big. With `dev->id` "+" these are the
 * filters the clock subscribes to when it connects (D-031).
 */
size_t mqtt_ha_v1_topic_count(void);
bool mqtt_ha_v1_topic(const mqtt_ha_device_t *dev, size_t index, char *topic, size_t size);

/**
 * True if `topic` (`len` bytes, not terminated) is one of the v1 topics above with a node id
 * of this clock: any name that ends in the MAC suffix of `dev->id` ("-96e080"). v1 changed its
 * names over time (befuns-96e080, f-v2024-96e080, marveltubes_mini-54e438), and Home Assistant
 * puts all of them on the v2 device because they share the MAC; the clock clears every such
 * retained topic with an empty retained message (D-031).
 */
bool mqtt_ha_v1_match(const mqtt_ha_device_t *dev, const char *topic, size_t len);

/** The state JSON from the current settings and `live` (malloc'd, free() it; NULL: no memory). */
char *mqtt_ha_state_json(const mqtt_ha_live_t *live);

/**
 * Entity of a command topic "<base>/<id>/<entity>/set" (not NUL-terminated, `len` bytes).
 * False if the topic is no command topic of this clock.
 */
bool mqtt_ha_command_entity(const char *base, const char *id, const char *topic, size_t len,
                            char *entity, size_t entity_size);

/**
 * Turn a command for `entity` into a settings patch (malloc'd JSON object for api_config_patch,
 * free() it), using the current settings and `mem` (updated when something is switched off).
 * Brightness goes to the level of the current period as in the on-device menu: disp.bright /
 * led.bright by day, night.bright / night.led while `night`.
 * ESP_ERR_NOT_FOUND: unknown entity; ESP_ERR_INVALID_ARG: payload not understood.
 */
esp_err_t mqtt_ha_command(const char *entity, const char *payload, size_t len, bool night,
                          mqtt_ha_memory_t *mem, char **patch);

typedef enum { MQTT_HA_NO_ACTION, MQTT_HA_RESTART, MQTT_HA_INSTALL } mqtt_ha_action_t;

/**
 * Commands that are no setting: the "Restart" button ("PRESS") and the firmware update entity
 * ("install": install the newest release). MQTT_HA_NO_ACTION for everything else.
 */
mqtt_ha_action_t mqtt_ha_action(const char *entity, const char *payload, size_t len);

// --- chips -----------------------------------------------------------------------------------

/**
 * Start the MQTT client if mqtt.on (and again whenever an mqtt.* setting changes). `faces` is
 * called to list the clock faces for discovery, `is_night` (may be NULL: always day) tells
 * whether night levels apply now. Needs the network and cfg.
 */
esp_err_t mqtt_ha_start(void (*faces)(void (*cb)(const char *name, void *ctx), void *ctx),
                        bool (*is_night)(void));

/** Send the state soon (e.g. after a change between day and night levels). */
void mqtt_ha_publish_soon(void);

typedef struct {
    const char *state; // "off", "connecting", "connected", "error"
    char error[64];
    uint32_t commands; // commands applied since start
} mqtt_ha_status_t;

void mqtt_ha_get_status(mqtt_ha_status_t *out);

#ifdef __cplusplus
}
#endif
