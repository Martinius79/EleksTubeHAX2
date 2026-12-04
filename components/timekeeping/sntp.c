// SPDX-License-Identifier: GPL-3.0-or-later
// SNTP on the chips (esp_netif_sntp). Started once the network is up (P4.1).

#include <string.h>
#include <sys/time.h>

#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "timekeeping.h"

static const char *TAG = "time";

static void (*s_hook)(time_t utc);

void tk_set_sync_hook(void (*hook)(time_t utc))
{
    s_hook = hook;
}

static void on_sync(struct timeval *tv)
{
    tk_set_source(TK_SOURCE_NTP, tv->tv_sec);
    if (s_hook) {
        s_hook(tv->tv_sec);
    }
    ESP_LOGI(TAG, "SNTP sync: %lld", (long long)tv->tv_sec);
}

esp_err_t tk_sntp_start(const char *server)
{
    // lwIP keeps only the pointer to the server name, so the name needs static storage
    static char s_server[64];
    if (!server || !*server || strlen(server) >= sizeof(s_server)) {
        return ESP_ERR_INVALID_ARG;
    }
    strlcpy(s_server, server, sizeof(s_server));
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG(s_server);
    cfg.sync_cb = on_sync;
    return esp_netif_sntp_init(&cfg);
}
