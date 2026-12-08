// SPDX-License-Identifier: GPL-3.0-or-later
// WiFi station, see net.h.

#include "net.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "mdns.h"
#include "timekeeping.h"

static const char *TAG = "net";

#define SCAN_MAX 20

static struct {
    portMUX_TYPE lock;
    esp_netif_t *netif;
    esp_timer_handle_t retry;
    bool want; // connect when possible (wifi.on and an SSID)
    bool mdns; // mDNS responder running
    net_status_t st;
} s = {.lock = portMUX_INITIALIZER_UNLOCKED};

static void set_state(net_state_t state)
{
    portENTER_CRITICAL(&s.lock);
    s.st.state = state;
    if (state != NET_CONNECTED) {
        s.st.ip[0] = '\0';
        s.st.rssi = 0;
    }
    portEXIT_CRITICAL(&s.lock);
}

void net_get_status(net_status_t *out)
{
    portENTER_CRITICAL(&s.lock);
    *out = s.st;
    portEXIT_CRITICAL(&s.lock);
    if (out->state == NET_CONNECTED) {
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            out->rssi = ap.rssi;
        }
    }
}

/** Host name: lower-case device name (or "elekstube") + the last three MAC bytes (P4.3). */
static void make_host_name(char *out, size_t size)
{
    char name[CFG_STR_MAX] = "";
    cfg_get_str("dev.name", name, sizeof(name));
    char base[20];
    size_t n = 0;
    for (const char *p = name; *p && n < sizeof(base) - 1; p++) {
        char c = (char)tolower((unsigned char)*p);
        if (isalnum((unsigned char)c) || c == '-') {
            base[n++] = c;
        } else if (n && base[n - 1] != '-') {
            base[n++] = '-'; // spaces and other characters become one '-'
        }
    }
    while (n && base[n - 1] == '-') {
        n--;
    }
    base[n] = '\0';
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(out, size, "%s-%02x%02x%02x", n ? base : "elekstube", mac[3], mac[4], mac[5]);
}

static void schedule(uint32_t ms)
{
    esp_timer_stop(s.retry); // fails harmlessly if not running
    esp_timer_start_once(s.retry, (uint64_t)ms * 1000);
}

static void on_retry(void *arg)
{
    if (s.want) {
        esp_err_t err = esp_wifi_connect();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "connect: %s", esp_err_to_name(err));
        }
    }
}

/** Read the settings and (re)connect, or stay off. */
static void apply(void)
{
    bool on = true;
    cfg_get_bool("wifi.on", &on);
    wifi_config_t wc = {0};
    cfg_get_str("wifi.ssid", (char *)wc.sta.ssid, sizeof(wc.sta.ssid));
    cfg_get_str("wifi.pass", (char *)wc.sta.password, sizeof(wc.sta.password));
    bool was_active = s.st.state == NET_CONNECTED || s.st.state == NET_CONNECTING;
    esp_timer_stop(s.retry);
    s.want = on && wc.sta.ssid[0];
    portENTER_CRITICAL(&s.lock);
    strlcpy(s.st.ssid, (const char *)wc.sta.ssid, sizeof(s.st.ssid));
    s.st.retries = 0;
    s.st.reason = 0;
    portEXIT_CRITICAL(&s.lock);
    if (was_active) {
        esp_wifi_disconnect();
    }
    if (!s.want) {
        set_state(on ? NET_NO_CONFIG : NET_OFF);
        ESP_LOGI(TAG, "%s", net_state_name(s.st.state));
        return;
    }
    wc.sta.threshold.authmode = wc.sta.password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    wc.sta.scan_method = WIFI_ALL_CHANNEL_SCAN; // strongest access point of the SSID
    wc.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &wc);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "config: %s", esp_err_to_name(err));
        return;
    }
    set_state(NET_CONNECTING);
    ESP_LOGI(TAG, "connecting to \"%s\"", s.st.ssid);
    schedule(was_active ? 500 : 10); // after a disconnect, let it finish first
}

/** Announce the host name via mDNS (<host>.local) and as the DHCP host name (P4.3). */
static void set_host_name(void)
{
    char host[sizeof(s.st.host)];
    make_host_name(host, sizeof(host));
    portENTER_CRITICAL(&s.lock);
    strlcpy(s.st.host, host, sizeof(s.st.host));
    portEXIT_CRITICAL(&s.lock);
    esp_netif_set_hostname(s.netif, host); // DHCP uses it from the next connection on
    if (s.mdns) {
        esp_err_t err = mdns_hostname_set(host);
        if (err == ESP_OK) {
            err = mdns_instance_name_set(host);
        }
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "mDNS name: %s", esp_err_to_name(err));
        }
    }
    ESP_LOGI(TAG, "host name %s", host);
}

static void on_setting(const char *key, void *arg)
{
    if (strcmp(key, "dev.name") == 0) {
        set_host_name();
        return;
    }
    if (strcmp(key, "wifi.on") == 0 || strcmp(key, "wifi.ssid") == 0 ||
        strcmp(key, "wifi.pass") == 0) {
        apply();
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *d = data;
        if (!s.want) {
            return;
        }
        portENTER_CRITICAL(&s.lock);
        uint32_t attempt = s.st.retries++;
        s.st.reason = d->reason;
        portEXIT_CRITICAL(&s.lock);
        set_state(NET_CONNECTING);
        uint32_t ms = net_backoff_ms(attempt);
        ESP_LOGI(TAG, "not connected (reason %u), next try in %lu s", d->reason,
                 (unsigned long)(ms / 1000));
        schedule(ms);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        portENTER_CRITICAL(&s.lock);
        snprintf(s.st.ip, sizeof(s.st.ip), IPSTR, IP2STR(&e->ip_info.ip));
        s.st.state = NET_CONNECTED;
        s.st.retries = 0;
        s.st.reason = 0;
        portEXIT_CRITICAL(&s.lock);
        ESP_LOGI(TAG, "connected, %s", s.st.host);
        tk_sntp_network_up();
    }
}

esp_err_t net_start(void)
{
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif");
    esp_err_t err = esp_event_loop_create_default();
    ESP_RETURN_ON_FALSE(err == ESP_OK || err == ESP_ERR_INVALID_STATE, err, TAG, "event loop");
    err = tk_sntp_init(); // before the first connection, so a server from DHCP is accepted
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SNTP: %s", esp_err_to_name(err));
    }
    s.netif = esp_netif_create_default_wifi_sta();
    ESP_RETURN_ON_FALSE(s.netif, ESP_ERR_NO_MEM, TAG, "sta netif");
    err = mdns_init();
    s.mdns = err == ESP_OK;
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "mDNS: %s", esp_err_to_name(err));
    }
    set_host_name();

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "wifi init");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "storage"); // own settings
    ESP_RETURN_ON_ERROR(
        esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_event, NULL), TAG,
        "events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL),
                        TAG, "events");
    const esp_timer_create_args_t targs = {.callback = on_retry, .name = "wifi_retry"};
    ESP_RETURN_ON_ERROR(esp_timer_create(&targs, &s.retry), TAG, "timer");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "mode");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");
    cfg_subscribe(on_setting, NULL);
    apply();
    return ESP_OK;
}

esp_err_t net_scan(void (*cb)(const char *ssid, int8_t rssi, bool open, void *ctx), void *ctx)
{
    wifi_scan_config_t sc = {.show_hidden = false};
    ESP_RETURN_ON_ERROR(esp_wifi_scan_start(&sc, true), TAG, "scan");
    uint16_t n = SCAN_MAX;
    wifi_ap_record_t *aps = calloc(SCAN_MAX, sizeof(wifi_ap_record_t));
    if (!aps) {
        esp_wifi_clear_ap_list();
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = esp_wifi_scan_get_ap_records(&n, aps);
    for (uint16_t i = 0; err == ESP_OK && i < n; i++) { // sorted by signal strength
        cb((const char *)aps[i].ssid, aps[i].rssi, aps[i].authmode == WIFI_AUTH_OPEN, ctx);
    }
    free(aps);
    return err;
}
