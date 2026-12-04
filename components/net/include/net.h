// SPDX-License-Identifier: GPL-3.0-or-later
// Network: WiFi station with automatic reconnect (growing delay, see net_backoff_ms()), host
// name via DHCP and mDNS (<host>.local, follows dev.name), and SNTP (tk_sntp_init) from the first
// IP address on. Settings: wifi.on, wifi.ssid, wifi.pass; changes take effect at once. Provisioning
// without credentials follows in P4.2.

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NET_BACKOFF_FIRST_MS 1000
#define NET_BACKOFF_MAX_MS   60000

typedef enum {
    NET_OFF,        // wifi.on is off
    NET_NO_CONFIG,  // no SSID
    NET_CONNECTING, // trying, or waiting for the next attempt
    NET_CONNECTED,  // has an IP address
} net_state_t;

typedef struct {
    net_state_t state;
    char ssid[33];
    char ip[16];      // "" while not connected
    char host[32];    // host name, e.g. "elekstube-a1b2c3"
    int8_t rssi;      // dBm, 0 while not connected
    uint32_t retries; // failed attempts since the last connection
    uint8_t reason;   // last disconnect reason (wifi_err_reason_t), 0 = none
} net_status_t;

// --- pure (host-tested) ----------------------------------------------------------------------

/** Delay before reconnect attempt `attempt` (0 = first): 1 s, 2 s, 4 s ... at most 60 s. */
uint32_t net_backoff_ms(uint32_t attempt);

const char *net_state_name(net_state_t state);

// --- chips -----------------------------------------------------------------------------------

/** Start WiFi with the current settings (needs NVS and cfg_init()). */
esp_err_t net_start(void);

void net_get_status(net_status_t *out);

/** Scan for access points (blocks ~2 s); `cb` is called per network, strongest first. */
esp_err_t net_scan(void (*cb)(const char *ssid, int8_t rssi, bool open, void *ctx), void *ctx);

#ifdef __cplusplus
}
#endif
