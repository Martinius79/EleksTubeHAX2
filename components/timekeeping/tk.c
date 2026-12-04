// SPDX-License-Identifier: GPL-3.0-or-later
// Keeps the process time zone in sync with the "time.tz" setting.

#include <string.h>

#include "config.h"
#include "esp_log.h"
#include "timekeeping.h"

static const char *TAG = "time";

static void apply_setting(void)
{
    char zone[CFG_STR_MAX];
    if (cfg_get_str("time.tz", zone, sizeof(zone)) != ESP_OK || tz_apply(zone) != ESP_OK) {
        ESP_LOGW(TAG, "unknown time zone '%s', using UTC", zone);
        tz_apply("Etc/UTC");
        return;
    }
    ESP_LOGI(TAG, "time zone %s (%s)", zone, tz_posix(zone));
}

static void on_setting(const char *key, void *arg)
{
    (void)arg;
    if (strcmp(key, "time.tz") == 0) {
        apply_setting();
    }
}

esp_err_t tk_init(void)
{
    apply_setting();
    return cfg_subscribe(on_setting, NULL);
}
