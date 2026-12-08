// SPDX-License-Identifier: GPL-3.0-or-later
// Factory reset, see factory.h.

#include "factory.h"

#include "config.h"
#include "esp_check.h"
#include "esp_log.h"
#include "faceview.h"
#include "storage.h"

static const char *TAG = "factory";

esp_err_t factory_reset(bool faces)
{
    ESP_LOGW(TAG, "factory reset%s", faces ? " including the stored faces" : "");
    if (faces) {
        esp_err_t err = faceview_with_files_closed(storage_format);
        if (err == ESP_ERR_INVALID_STATE) {
            err = storage_format(); // no display: no face can be open
        }
        ESP_RETURN_ON_ERROR(err, TAG, "format");
    }
    ESP_RETURN_ON_ERROR(cfg_reset(NULL), TAG, "reset");
    return cfg_flush();
}
