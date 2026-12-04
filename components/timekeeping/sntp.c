// SPDX-License-Identifier: GPL-3.0-or-later
// SNTP on the chips (esp_netif_sntp), see tk_sntp_init(). Settings: time.ntp_on, time.ntp,
// time.ntp2, time.ntp3, time.ntp_min, time.ntp_dhcp; changes take effect at once.

#include <stdio.h>
#include <string.h>
#include <sys/time.h>

#include "config.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "lwip/ip_addr.h"
#include "timekeeping.h"

static const char *TAG = "time";

static const char *const KEYS[TK_NTP_SERVERS] = {"time.ntp", "time.ntp2", "time.ntp3"};

static struct {
    void (*hook)(time_t utc);
    bool active;  // esp_netif_sntp is initialised
    bool online;  // the network has been up (SNTP may run)
    bool running; // SNTP was started
    bool dhcp;    // slot 0 is reserved for a server from DHCP
    // lwIP keeps only pointers to the names, so they need static storage
    char names[TK_NTP_SERVERS][CFG_STR_MAX];
} s;

void tk_set_sync_hook(void (*hook)(time_t utc))
{
    s.hook = hook;
}

static void on_sync(struct timeval *tv)
{
    tk_set_source(TK_SOURCE_NTP, tv->tv_sec);
    if (s.hook) {
        s.hook(tv->tv_sec);
    }
    ESP_LOGI(TAG, "SNTP sync: %lld", (long long)tv->tv_sec);
}

/** (Re)configure SNTP from the settings; starts it if the network has been up. */
static void apply(void)
{
    if (s.active) {
        esp_netif_sntp_deinit();
        s.active = false;
        s.running = false;
    }
    bool on = true;
    cfg_get_bool("time.ntp_on", &on);
    if (!on) {
        ESP_LOGI(TAG, "SNTP off");
        return;
    }
    bool dhcp = false;
    cfg_get_bool("time.ntp_dhcp", &dhcp);
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(0, {});
    for (int i = 0; i < TK_NTP_SERVERS; i++) {
        s.names[i][0] = '\0';
        cfg_get_str(KEYS[i], s.names[i], sizeof(s.names[i]));
        if (s.names[i][0]) {
            cfg.servers[cfg.num_of_servers++] = s.names[i];
        }
    }
    if (cfg.num_of_servers == 0 && !dhcp) {
        ESP_LOGW(TAG, "SNTP: no server set");
        return;
    }
    if (dhcp) {
        // A server from DHCP replaces the whole list in lwIP; after every new IP address the
        // configured servers are set again from slot 1 on, so slot 0 is the DHCP server.
        cfg.server_from_dhcp = true;
        cfg.renew_servers_after_new_IP = cfg.num_of_servers > 0;
        cfg.ip_event_to_renew = IP_EVENT_STA_GOT_IP;
        cfg.index_of_first_server = 1;
    }
    s.dhcp = dhcp;
    cfg.start = s.online;
    cfg.wait_for_sync = false;
    cfg.sync_cb = on_sync;
    int32_t minutes = 60;
    cfg_get_int("time.ntp_min", &minutes);
    esp_sntp_set_sync_interval((uint32_t)minutes * 60 * 1000);
    esp_err_t err = esp_netif_sntp_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SNTP: %s", esp_err_to_name(err));
        return;
    }
    s.active = true;
    s.running = s.online;
    ESP_LOGI(TAG, "SNTP %s: %s%s%s%s%s%s, every %ld min", s.online ? "started" : "ready",
             dhcp ? "DHCP, " : "", s.names[0], s.names[1][0] ? ", " : "", s.names[1],
             s.names[2][0] ? ", " : "", s.names[2], (long)minutes);
}

static void on_setting(const char *key, void *arg)
{
    if (strncmp(key, "time.ntp", 8) == 0) {
        apply();
    }
}

esp_err_t tk_sntp_init(void)
{
    apply();
    return cfg_subscribe(on_setting, NULL);
}

void tk_sntp_network_up(void)
{
    s.online = true;
    if (s.active && !s.running) {
        esp_err_t err = esp_netif_sntp_start();
        s.running = err == ESP_OK;
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "SNTP start: %s", esp_err_to_name(err));
        }
    }
}

bool tk_sntp_server(int index, char *name, size_t size, unsigned *reach)
{
    name[0] = '\0';
    *reach = 0;
    if (!s.running || index < 0 || index >= CONFIG_LWIP_SNTP_MAX_SERVERS) {
        return false;
    }
    const char *n = esp_sntp_getservername((u8_t)index);
    if (n && *n) {
        snprintf(name, size, "%s", n);
    } else {
        const ip_addr_t *ip = esp_sntp_getserver((u8_t)index);
        if (!ip || ip_addr_isany(ip)) {
            return false;
        }
        ipaddr_ntoa_r(ip, name, (int)size);
    }
    esp_netif_sntp_reachability((unsigned)index, reach);
    return true;
}
