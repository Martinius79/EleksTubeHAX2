// SPDX-License-Identifier: GPL-3.0-or-later
// Firmware update on the chips (esp_ota_ops), see ota.h.

#include <stdio.h>
#include <string.h>
#include <sys/lock.h>

#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "ota.h"
#include "sdkconfig.h"

static const char *TAG = "ota";

// ESP-IDF maps one image at a time to check it; a second task would get an error instead
static _lock_t s_image_lock;

static struct {
    bool busy;
    bool started; // esp_ota_begin() done (header checked)
    esp_ota_handle_t handle;
    const esp_partition_t *target;
    uint8_t head[OTA_HEADER_BYTES];
    size_t head_len;
    size_t written;
    size_t size;
    esp_timer_handle_t confirm;
    bool (*healthy)(void);
    int64_t confirm_from_us, give_up_us;
} s;

static void set_msg(char *msg, size_t size, const char *text)
{
    if (msg && size) {
        snprintf(msg, size, "%s", text);
    }
}

static esp_err_t running_info(ota_image_info_t *out)
{
    uint8_t buf[OTA_HEADER_BYTES];
    const esp_partition_t *running = esp_ota_get_running_partition();
    ESP_RETURN_ON_FALSE(running, ESP_FAIL, TAG, "no running partition");
    ESP_RETURN_ON_ERROR(esp_partition_read(running, 0, buf, sizeof(buf)), TAG, "read");
    return ota_parse_header(buf, sizeof(buf), out);
}

esp_err_t ota_begin(size_t size)
{
    ESP_RETURN_ON_FALSE(!s.busy, ESP_ERR_INVALID_STATE, TAG, "update already running");
    s.target = esp_ota_get_next_update_partition(NULL);
    ESP_RETURN_ON_FALSE(s.target, ESP_ERR_NOT_FOUND, TAG, "no second app slot");
    ESP_RETURN_ON_FALSE(size == 0 || size <= s.target->size, ESP_ERR_INVALID_SIZE, TAG,
                        "image larger than the slot");
    s.busy = true;
    s.started = false;
    s.head_len = 0;
    s.written = 0;
    s.size = size;
    ESP_LOGI(TAG, "update into %s (%u bytes)", s.target->label, (unsigned)size);
    return ESP_OK;
}

/** Check the collected header against the running firmware and start writing. */
static esp_err_t start(char *msg, size_t msg_size)
{
    ota_image_info_t image, running;
    esp_err_t err = ota_parse_header(s.head, s.head_len, &image);
    if (err != ESP_OK) {
        set_msg(msg, msg_size, "not a firmware image");
        return ESP_ERR_INVALID_ARG;
    }
    if (running_info(&running) != ESP_OK) {
        set_msg(msg, msg_size, "cannot read the running firmware");
        return ESP_FAIL;
    }
    if (!ota_compatible(&image, &running, msg, msg_size)) {
        return ESP_ERR_INVALID_ARG;
    }
    err = esp_ota_begin(s.target, OTA_WITH_SEQUENTIAL_WRITES, &s.handle);
    if (err != ESP_OK) {
        set_msg(msg, msg_size, esp_err_to_name(err));
        return err;
    }
    s.started = true;
    ESP_LOGI(TAG, "image %s accepted", image.version);
    err = esp_ota_write(s.handle, s.head, s.head_len);
    if (err != ESP_OK) {
        set_msg(msg, msg_size, esp_err_to_name(err));
    }
    return err;
}

esp_err_t ota_write(const void *data, size_t len, char *msg, size_t msg_size)
{
    ESP_RETURN_ON_FALSE(s.busy, ESP_ERR_INVALID_STATE, TAG, "no update running");
    const uint8_t *p = data;
    if (s.size && s.written + len > s.size) {
        set_msg(msg, msg_size, "more data than announced");
        return ESP_ERR_INVALID_SIZE;
    }
    s.written += len;
    if (!s.started) {
        size_t n = OTA_HEADER_BYTES - s.head_len;
        n = n < len ? n : len;
        memcpy(s.head + s.head_len, p, n);
        s.head_len += n;
        p += n;
        len -= n;
        if (s.head_len < OTA_HEADER_BYTES) {
            return ESP_OK;
        }
        esp_err_t err = start(msg, msg_size);
        if (err != ESP_OK) {
            return err;
        }
    }
    if (len == 0) {
        return ESP_OK;
    }
    esp_err_t err = esp_ota_write(s.handle, p, len);
    if (err != ESP_OK) {
        set_msg(msg, msg_size, esp_err_to_name(err));
    }
    return err;
}

void ota_abort(void)
{
    if (s.started) {
        esp_ota_abort(s.handle);
    }
    if (s.busy) {
        ESP_LOGW(TAG, "update cancelled after %u bytes", (unsigned)s.written);
    }
    s.busy = false;
    s.started = false;
}

esp_err_t ota_finish(char *version, size_t version_size, char *msg, size_t msg_size)
{
    ESP_RETURN_ON_FALSE(s.busy, ESP_ERR_INVALID_STATE, TAG, "no update running");
    if (!s.started) {
        set_msg(msg, msg_size, "image too short");
        ota_abort();
        return ESP_ERR_INVALID_SIZE;
    }
    _lock_acquire(&s_image_lock);
    esp_err_t err = esp_ota_end(s.handle); // checks segments, checksum and SHA-256
    s.started = false;
    if (err == ESP_OK) {
        err = esp_ota_set_boot_partition(s.target);
    }
    _lock_release(&s_image_lock);
    s.busy = false;
    if (err != ESP_OK) {
        set_msg(msg, msg_size,
                err == ESP_ERR_OTA_VALIDATE_FAILED ? "image damaged or incomplete"
                                                   : esp_err_to_name(err));
        ESP_LOGW(TAG, "update failed: %s", esp_err_to_name(err));
        return err;
    }
    esp_app_desc_t desc;
    if (version && version_size) {
        version[0] = '\0';
        if (esp_ota_get_partition_description(s.target, &desc) == ESP_OK) {
            snprintf(version, version_size, "%s", desc.version);
        }
    }
    ESP_LOGI(TAG, "update written (%u bytes), boots from %s next", (unsigned)s.written,
             s.target->label);
    return ESP_OK;
}

static bool pending(void)
{
    esp_ota_img_states_t state;
    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
           state == ESP_OTA_IMG_PENDING_VERIFY;
}

#define CONFIRM_CHECK_MS 5000

static void confirm(void)
{
    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "firmware confirmed");
    } else {
        ESP_LOGW(TAG, "confirm: %s", esp_err_to_name(err));
    }
}

static void on_check(void *arg)
{
    int64_t now = esp_timer_get_time();
    if (now >= s.confirm_from_us && (!s.healthy || s.healthy())) {
        esp_timer_stop(s.confirm);
        confirm();
    } else if (now >= s.give_up_us) {
        ESP_LOGE(TAG, "new firmware not healthy in time, returning to the previous one");
        esp_ota_mark_app_invalid_rollback_and_reboot();
        esp_restart(); // if the call above returned: the reset rolls back as well
    }
}

void ota_confirm_when(bool (*healthy)(void), uint32_t min_ms, uint32_t max_ms)
{
    if (!pending()) {
        return;
    }
    ESP_LOGI(TAG, "new firmware: confirmed when healthy after %lu s, rollback after %lu s",
             (unsigned long)min_ms / 1000, (unsigned long)max_ms / 1000);
    s.healthy = healthy;
    s.confirm_from_us = (int64_t)min_ms * 1000;
    s.give_up_us = (int64_t)max_ms * 1000;
    const esp_timer_create_args_t args = {.callback = on_check, .name = "ota_confirm"};
    if (!s.confirm && esp_timer_create(&args, &s.confirm) != ESP_OK) {
        confirm(); // better confirmed now than rolled back for no reason
        return;
    }
    esp_timer_start_periodic(s.confirm, CONFIRM_CHECK_MS * 1000);
}

void ota_get_status(ota_status_t *out)
{
    memset(out, 0, sizeof(*out));
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *other = esp_ota_get_next_update_partition(NULL);
    snprintf(out->running, sizeof(out->running), "%s", running ? running->label : "");
    snprintf(out->version, sizeof(out->version), "%s", esp_app_get_description()->version);
    esp_ota_img_states_t state;
    out->state = "unknown";
    if (running && esp_ota_get_state_partition(running, &state) == ESP_OK) {
        out->state = state == ESP_OTA_IMG_PENDING_VERIFY ? "pending" : "valid";
    } else if (running) {
        out->state = "valid"; // never written by an update (flashed over USB)
    }
    if (other) {
        snprintf(out->other, sizeof(out->other), "%s", other->label);
        esp_app_desc_t desc;
        if (esp_ota_get_partition_description(other, &desc) == ESP_OK) {
            snprintf(out->other_version, sizeof(out->other_version), "%s", desc.version);
        }
    }
    _lock_acquire(&s_image_lock);
    out->rollback_possible = esp_ota_check_rollback_is_possible();
    _lock_release(&s_image_lock);
#ifdef CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
    out->rollback_supported = true;
#endif
    out->busy = s.busy;
}
