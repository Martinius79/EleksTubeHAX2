// SPDX-License-Identifier: GPL-3.0-or-later
// REST API over HTTP (esp_http_server), see docs/API.md. Optional password (setting api.pass,
// HTTP Basic authentication, D-023). Secret settings are never sent out.

#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define API_PORT 80

// --- pure (host-tested) ----------------------------------------------------------------------

/**
 * All settings as a JSON object key -> value (secrets left out). Returns a malloc'd string
 * (free() it), NULL if out of memory.
 */
char *api_config_json(void);

/**
 * One setting (0 .. cfg_item_count() - 1) as a JSON object with type, value, default, limits, help
 * and, for secrets, only "set". One at a time: all of them together need more memory than an
 * ESP32-S2 has left. malloc'd (free() it), NULL if out of memory or range.
 */
char *api_config_schema_item(size_t index);

/**
 * Apply a JSON object key -> value (null = back to the default). All values are checked first;
 * nothing is changed if one is invalid. On error `msg` names the key and the reason.
 * ESP_ERR_INVALID_ARG for bad JSON or values, ESP_ERR_NOT_FOUND for an unknown key.
 */
esp_err_t api_config_patch(const char *json, size_t len, char *msg, size_t msg_size);

/**
 * Let api_config_patch() refuse clock.face values for which `known` returns false (unknown
 * clock faces). NULL (the default) accepts every name.
 */
void api_set_face_check(bool (*known)(const char *name));

/**
 * True if `password` is empty or the Authorization header carries it (Basic, any user name).
 * The comparison takes the same time for every wrong password of a given length.
 */
bool api_auth_ok(const char *authorization, const char *password);

/** Decode base64 (standard alphabet, padding optional). Returns the length, -1 if invalid. */
int api_base64_decode(const char *in, unsigned char *out, size_t out_size);

// --- chips -----------------------------------------------------------------------------------

/** Start the HTTP server on API_PORT (needs esp_netif, cfg and the face store). */
esp_err_t api_start(void);

/** Save the settings and restart after a short delay, so a pending answer can leave first. */
esp_err_t api_schedule_reboot(void);

#ifdef __cplusplus
}
#endif
