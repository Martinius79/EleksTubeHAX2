// SPDX-License-Identifier: GPL-3.0-or-later
// LittleFS mount, see storage.h.

#include "storage.h"

#include "esp_check.h"
#include "esp_littlefs.h"
#include "esp_log.h"

static const char *TAG = "storage";

#define PARTITION "storage"

esp_err_t storage_mount(void)
{
    const esp_vfs_littlefs_conf_t conf = {
        .base_path = STORAGE_BASE,
        .partition_label = PARTITION,
        .format_if_mount_failed = false,
    };
    ESP_RETURN_ON_ERROR(esp_vfs_littlefs_register(&conf), TAG, "mount");
    size_t total = 0, used = 0;
    ESP_RETURN_ON_ERROR(esp_littlefs_info(PARTITION, &total, &used), TAG, "info");
    ESP_LOGI(TAG, "mounted, %u of %u KB used", (unsigned)(used / 1024), (unsigned)(total / 1024));
    return ESP_OK;
}
