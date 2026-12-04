// SPDX-License-Identifier: GPL-3.0-or-later
// App image header check (pure, host-tested), see ota.h.

#include <stdio.h>
#include <string.h>

#include "ota.h"

#define IMAGE_MAGIC  0xE9
#define DESC_MAGIC   0xABCD5432u
#define DESC_OFFSET  32 // image header (24) + first segment header (8)
#define DESC_VERSION (DESC_OFFSET + 16)
#define DESC_PROJECT (DESC_OFFSET + 48)

static uint32_t le32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void copy_str(char *out, size_t size, const uint8_t *src, size_t max)
{
    size_t n = 0;
    while (n < max && n + 1 < size && src[n]) {
        out[n] = (char)src[n];
        n++;
    }
    out[n] = '\0';
}

esp_err_t ota_parse_header(const uint8_t *buf, size_t len, ota_image_info_t *out)
{
    if (len < OTA_HEADER_BYTES) {
        return ESP_ERR_INVALID_SIZE;
    }
    if (buf[0] != IMAGE_MAGIC || le32(buf + DESC_OFFSET) != DESC_MAGIC) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    out->spi_mode = buf[2];
    out->spi_speed_size = buf[3];
    out->chip_id = (uint16_t)(buf[12] | buf[13] << 8);
    copy_str(out->version, sizeof(out->version), buf + DESC_VERSION, 32);
    copy_str(out->project, sizeof(out->project), buf + DESC_PROJECT, 32);
    return ESP_OK;
}

bool ota_compatible(const ota_image_info_t *image, const ota_image_info_t *running, char *msg,
                    size_t msg_size)
{
    const char *why = NULL;
    if (strcmp(image->project, running->project) != 0) {
        why = "not an EleksTubeHAX2 firmware";
    } else if (image->chip_id != running->chip_id) {
        why = "built for another chip";
    } else if (image->spi_mode != running->spi_mode ||
               image->spi_speed_size != running->spi_speed_size) {
        why = "built for another flash variant (size, mode or speed)";
    }
    if (why && msg && msg_size) {
        snprintf(msg, msg_size, "%s", why);
    }
    return why == NULL;
}
