// SPDX-License-Identifier: GPL-3.0-or-later
// WiFi station, see net.h.

#include "net.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "config.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mdns.h"
#include "timekeeping.h"

static const char *TAG = "net";

#define SCAN_MAX       20
#define AP_CHECK_MS    2000
#define AP_MAX_CLIENTS 4
#define AP_RETRY_MS    15000 // next attempt while someone uses the setup network, or after a refusal
#define DNS_PORT       53

static struct {
    portMUX_TYPE lock;
    esp_netif_t *netif;
    esp_timer_handle_t retry;
    bool want;  // connect when possible (wifi.on and an SSID)
    bool force; // next attempt even while the setup network is in use (new settings)
    bool mdns;  // mDNS responder running
    esp_netif_t *ap_netif;
    esp_timer_handle_t ap_timer;
    int64_t offline_since_us; // last connection lost (or start)
    TaskHandle_t dns_task;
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

/** Lower-case `name` with every run of other characters as one '-'; returns the length. */
static size_t host_part(const char *name, char *out, size_t size)
{
    size_t n = 0;
    for (const char *p = name ? name : ""; *p && n < size - 1; p++) {
        char c = (char)tolower((unsigned char)*p);
        if (isalnum((unsigned char)c) || c == '-') {
            out[n++] = c;
        } else if (n && out[n - 1] != '-') {
            out[n++] = '-'; // spaces and other characters become one '-'
        }
    }
    while (n && out[n - 1] == '-') {
        n--;
    }
    out[n] = '\0';
    return n;
}

/**
 * Host name as in v1: lower-case device name + the last three MAC bytes (P4.3). The device name
 * is `dev.name`, or the board's own name (e.g. "IPSTube") while that is empty.
 */
static void make_host_name(char *out, size_t size)
{
    char name[CFG_STR_MAX] = "";
    cfg_get_str("dev.name", name, sizeof(name));
    char base[20];
    if (!host_part(name, base, sizeof(base))) {
        const board_profile_t *board = board_get_active();
        if (!host_part(board ? board->device : NULL, base, sizeof(base))) {
            strlcpy(base, "elekstubehax2", sizeof(base));
        }
    }
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(out, size, "%s-%02x%02x%02x", base, mac[3], mac[4], mac[5]);
}

static void schedule(uint32_t ms)
{
    esp_timer_stop(s.retry); // fails harmlessly if not running
    esp_timer_start_once(s.retry, (uint64_t)ms * 1000);
}

static void on_retry(void *arg)
{
    if (s.want && s.st.ap_clients && !s.force) {
        // connection attempts scan all channels, which disturbs phones on the setup network
        schedule(AP_RETRY_MS);
        return;
    }
    s.force = false;
    if (s.want) {
        esp_err_t err = esp_wifi_connect();
        if (err != ESP_OK) {
            // no event follows a refused attempt, so without this the clock would stay offline
            ESP_LOGW(TAG, "connect: %s", esp_err_to_name(err));
            if (s.st.state != NET_CONNECTED) {
                schedule(AP_RETRY_MS);
            }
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
    s.force = true;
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

// --- setup network (P4.2) --------------------------------------------------------------------

/** Answers every DNS query on the setup network with the clock's address (captive portal). */
static void dns_task(void *arg)
{
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(DNS_PORT)};
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (sock < 0 || bind(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        ESP_LOGE(TAG, "DNS socket failed");
        if (sock >= 0) {
            close(sock);
        }
        s.dns_task = NULL;
        vTaskDelete(NULL);
        return;
    }
    struct in_addr ap_ip;
    inet_aton(NET_AP_IP, &ap_ip);
    uint8_t ip[4];
    memcpy(ip, &ap_ip.s_addr, 4); // network byte order
    uint8_t query[256], answer[300];
    for (;;) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        int n = recvfrom(sock, query, sizeof(query), 0, (struct sockaddr *)&from, &from_len);
        if (n <= 0 || !s.st.ap || from.sin_addr.s_addr == htonl(INADDR_LOOPBACK)) {
            continue;
        }
        if ((from.sin_addr.s_addr & htonl(0xFFFFFF00)) != (ap_ip.s_addr & htonl(0xFFFFFF00))) {
            continue; // only clients of the setup network
        }
        int len = net_dns_answer(query, (size_t)n, ip, answer, sizeof(answer));
        if (len > 0) {
            sendto(sock, answer, (size_t)len, 0, (struct sockaddr *)&from, from_len);
        }
    }
}

/**
 * A mode change during a connection attempt leaves the driver stuck in "connecting" (no event,
 * further connects fail with ESP_ERR_WIFI_CONN): abort the attempt and start a new one.
 */
static void resume_station(void)
{
    if (s.want && s.st.state != NET_CONNECTED) {
        esp_wifi_disconnect();
        schedule(500);
    }
}

static void ap_open(void)
{
    if (!s.ap_netif) {
        s.ap_netif = esp_netif_create_default_wifi_ap(); // 192.168.4.1 with DHCP server
        if (!s.ap_netif) {
            ESP_LOGE(TAG, "setup network: no netif");
            return;
        }
    }
    wifi_config_t ac = {0};
    strlcpy((char *)ac.ap.ssid, s.st.host, sizeof(ac.ap.ssid));
    ac.ap.ssid_len = (uint8_t)strlen((const char *)ac.ap.ssid);
    ac.ap.channel = 1;
    ac.ap.max_connection = AP_MAX_CLIENTS;
    ac.ap.authmode = WIFI_AUTH_OPEN;
    cfg_get_str("wifi.appass", (char *)ac.ap.password, sizeof(ac.ap.password));
    if (strlen((const char *)ac.ap.password) >= 8) {
        ac.ap.authmode = WIFI_AUTH_WPA2_PSK;
    } else if (ac.ap.password[0]) {
        ESP_LOGW(TAG, "wifi.appass shorter than 8 characters - setup network stays open");
        ac.ap.password[0] = '\0';
    }
    esp_err_t err = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_AP, &ac);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "setup network: %s", esp_err_to_name(err));
        esp_wifi_set_mode(WIFI_MODE_STA);
        return;
    }
    portENTER_CRITICAL(&s.lock);
    s.st.ap = true;
    strlcpy(s.st.ap_ssid, (const char *)ac.ap.ssid, sizeof(s.st.ap_ssid));
    s.st.ap_clients = 0;
    portEXIT_CRITICAL(&s.lock);
    if (!s.dns_task) {
        xTaskCreate(dns_task, "dns", 3072, NULL, 3, &s.dns_task);
    }
    resume_station();
    ESP_LOGI(TAG, "setup network \"%s\" open (%s), http://%s/", s.st.ap_ssid,
             ac.ap.authmode == WIFI_AUTH_OPEN ? "no password" : "WPA2", NET_AP_IP);
}

static void ap_close(void)
{
    esp_wifi_set_mode(WIFI_MODE_STA);
    resume_station();
    portENTER_CRITICAL(&s.lock);
    s.st.ap = false;
    s.st.ap_clients = 0;
    portEXIT_CRITICAL(&s.lock);
    ESP_LOGI(TAG, "setup network closed");
}

static bool s_force_ap; // safe mode: setup network always open

void net_force_ap(bool on)
{
    s_force_ap = on;
}

/** Open or close the setup network according to wifi.ap and the connection state. */
static void on_ap_check(void *arg)
{
    int32_t mode = NET_AP_AUTO;
    bool on = true;
    cfg_get_int("wifi.ap", &mode);
    cfg_get_bool("wifi.on", &on);
    if (s_force_ap) {
        mode = NET_AP_ALWAYS;
    }
    uint32_t offline_ms = (uint32_t)((esp_timer_get_time() - s.offline_since_us) / 1000);
    bool want = net_ap_wanted((net_ap_mode_t)mode, on, s.st.state, offline_ms);
    if (want && !s.st.ap) {
        ap_open();
    } else if (!want && s.st.ap) {
        ap_close();
    }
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
    } else if (strcmp(key, "wifi.appass") == 0 && s.st.ap) {
        ap_close(); // reopened with the new password by the next check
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
        if (s.st.state == NET_CONNECTED) {
            s.offline_since_us = esp_timer_get_time();
            s.st.disconnects++;
        }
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
        wifi_ap_record_t ap = {0};
        esp_wifi_sta_get_ap_info(&ap);
        ESP_LOGI(TAG, "connected, %s, channel %u, %d dBm", s.st.host, ap.primary, ap.rssi);
        tk_sntp_network_up();
        on_ap_check(NULL); // close the setup network at once
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        s.st.ap_clients++;
        ESP_LOGI(TAG, "setup network: %u client(s)", s.st.ap_clients);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STADISCONNECTED) {
        s.st.ap_clients = s.st.ap_clients ? s.st.ap_clients - 1 : 0;
    }
}

esp_err_t net_start(void)
{
    // the driver reports every step, about 40 lines per start: too much for the remote log (P5.10)
    static const char *const CHATTY[] = {"wifi", "wifi_init", "pp", "net80211", "phy_init"};
    for (size_t i = 0; i < sizeof(CHATTY) / sizeof(CHATTY[0]); i++) {
        esp_log_level_set(CHATTY[i], ESP_LOG_WARN);
    }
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
    ESP_RETURN_ON_ERROR(
        esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_STACONNECTED, on_event, NULL), TAG,
        "events");
    ESP_RETURN_ON_ERROR(
        esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_AP_STADISCONNECTED, on_event, NULL), TAG,
        "events");
    const esp_timer_create_args_t targs = {.callback = on_retry, .name = "wifi_retry"};
    ESP_RETURN_ON_ERROR(esp_timer_create(&targs, &s.retry), TAG, "timer");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "mode");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start");
    cfg_subscribe(on_setting, NULL);
    s.offline_since_us = esp_timer_get_time();
    apply();
    const esp_timer_create_args_t aargs = {.callback = on_ap_check, .name = "wifi_ap"};
    ESP_RETURN_ON_ERROR(esp_timer_create(&aargs, &s.ap_timer), TAG, "timer");
    ESP_RETURN_ON_ERROR(esp_timer_start_periodic(s.ap_timer, AP_CHECK_MS * 1000), TAG, "timer");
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
