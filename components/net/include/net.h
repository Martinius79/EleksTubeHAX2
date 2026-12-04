// SPDX-License-Identifier: GPL-3.0-or-later
// Network: WiFi station with automatic reconnect (growing delay, see net_backoff_ms()), host
// name via DHCP and mDNS (<host>.local, follows dev.name), and SNTP (tk_sntp_init) from the first
// IP address on. Settings: wifi.on, wifi.ssid, wifi.pass; changes take effect at once.
// Setup access point (P4.2): without credentials, or while the network cannot be reached, the
// clock opens its own network (named like its host name, settings wifi.ap / wifi.appass); a
// DNS responder sends every name to the clock, so phones open the web UI as a captive portal.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NET_BACKOFF_FIRST_MS 1000
#define NET_BACKOFF_MAX_MS   60000
#define NET_AP_AFTER_MS      120000 // auto mode: open the setup network after this long offline
#define NET_AP_IP            "192.168.4.1"

typedef enum {
    NET_AP_NEVER, // wifi.ap = 0
    NET_AP_AUTO,  // 1: without credentials or after NET_AP_AFTER_MS without connection
    NET_AP_ALWAYS,
} net_ap_mode_t;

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
    bool ap;          // setup network open
    char ap_ssid[33]; // its name
    uint8_t ap_clients;
    uint32_t disconnects; // lost connections since start (long-run statistics, P5.8)
} net_status_t;

// --- pure (host-tested) ----------------------------------------------------------------------

/** Delay before reconnect attempt `attempt` (0 = first): 1 s, 2 s, 4 s ... at most 60 s. */
uint32_t net_backoff_ms(uint32_t attempt);

const char *net_state_name(net_state_t state);

/**
 * Should the setup network be open? `wifi_on`: setting wifi.on; `offline_ms`: time since the
 * last connection was lost (or since start).
 */
bool net_ap_wanted(net_ap_mode_t mode, bool wifi_on, net_state_t state, uint32_t offline_ms);

/**
 * Answer a DNS query with `ip` (IPv4, network byte order in the 4 bytes) for every A question,
 * so all names lead to the clock (captive portal). Other query types get an empty answer.
 * Returns the answer length, or -1 if `query` is not a usable DNS query.
 */
int net_dns_answer(const uint8_t *query, size_t len, const uint8_t ip[4], uint8_t *out,
                   size_t out_size);

// --- chips -----------------------------------------------------------------------------------

/** Start WiFi with the current settings (needs NVS and cfg_init()). */
esp_err_t net_start(void);

/** Keep the setup network open regardless of `wifi.ap` (safe mode). Call before net_start(). */
void net_force_ap(bool on);

void net_get_status(net_status_t *out);

/** Scan for access points (blocks ~2 s); `cb` is called per network, strongest first. */
esp_err_t net_scan(void (*cb)(const char *ssid, int8_t rssi, bool open, void *ctx), void *ctx);

#ifdef __cplusplus
}
#endif
