// SPDX-License-Identifier: GPL-3.0-or-later
// LittleFS mount, see storage.h.

#include "storage.h"

#include <errno.h>
#include <sys/stat.h>

#include "esp_check.h"
#include "esp_littlefs.h"
#include "esp_log.h"

static const char *TAG = "storage";

#define PARTITION "storage"

static esp_err_t make_dirs(void)
{
    if (mkdir(STORAGE_FACES, 0775) != 0 && errno != EEXIST) {
        ESP_LOGE(TAG, "mkdir %s: errno %d", STORAGE_FACES, errno);
        return ESP_FAIL;
    }
    return ESP_OK;
}

static esp_err_t do_mount(void)
{
    const esp_vfs_littlefs_conf_t conf = {
        .base_path = STORAGE_BASE,
        .partition_label = PARTITION,
        .format_if_mount_failed = false,
    };
    ESP_RETURN_ON_ERROR(esp_vfs_littlefs_register(&conf), TAG, "mount");
    ESP_RETURN_ON_ERROR(make_dirs(), TAG, "dirs");
    storage_info_t info;
    storage_get_info(&info);
    ESP_LOGI(TAG, "mounted, %u of %u KB used", (unsigned)(info.used / 1024),
             (unsigned)(info.total / 1024));
    return ESP_OK;
}

esp_err_t storage_mount(void)
{
    return do_mount();
}

void storage_get_info(storage_info_t *info)
{
    *info = (storage_info_t){0};
    info->mounted = esp_littlefs_mounted(PARTITION);
    if (info->mounted && esp_littlefs_info(PARTITION, &info->total, &info->used) != ESP_OK) {
        info->total = info->used = 0;
    }
}

esp_err_t storage_format(void)
{
    ESP_LOGW(TAG, "formatting");
    ESP_RETURN_ON_ERROR(esp_littlefs_format(PARTITION), TAG, "format");
    if (!esp_littlefs_mounted(PARTITION)) {
        return do_mount();
    }
    return make_dirs();
}
