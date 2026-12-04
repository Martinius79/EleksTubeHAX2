// SPDX-License-Identifier: GPL-3.0-or-later
// Firmware update into the other app slot (P5.1): checks that the image belongs to this project
// and variant before writing, verifies it after writing, then boots it once. With the bootloader
// option APP_ROLLBACK the new firmware must confirm itself (ota_confirm_when()); if it resets
// before that, the bootloader returns to the previous one.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Bytes needed from the start of an app image to check it (image header + app descriptor). */
#define OTA_HEADER_BYTES 288

typedef struct {
    char version[33];
    char project[33];
    uint16_t chip_id;       // esp_chip_id_t
    uint8_t spi_mode;       // flash mode of the variant (DIO, QIO ...)
    uint8_t spi_speed_size; // flash frequency (low nibble) and size (high nibble)
} ota_image_info_t;

// --- pure (host-tested) ----------------------------------------------------------------------

/**
 * Read the image header and app descriptor from the first OTA_HEADER_BYTES of an app image.
 * ESP_ERR_INVALID_SIZE if `len` is too short, ESP_ERR_INVALID_ARG if it is no app image.
 */
esp_err_t ota_parse_header(const uint8_t *buf, size_t len, ota_image_info_t *out);

/**
 * True if `image` may replace `running`: same project, chip and flash settings (= same image
 * variant). Otherwise `msg` says why.
 */
bool ota_compatible(const ota_image_info_t *image, const ota_image_info_t *running, char *msg,
                    size_t msg_size);

// --- chips -----------------------------------------------------------------------------------

/** Start an update of `size` bytes (0 = unknown). Only one update at a time. */
esp_err_t ota_begin(size_t size);

/** Write the next part of the image; the first OTA_HEADER_BYTES are checked before writing. */
esp_err_t ota_write(const void *data, size_t len, char *msg, size_t msg_size);

/** Verify the written image and boot it next time. On success `version` holds its version. */
esp_err_t ota_finish(char *version, size_t version_size, char *msg, size_t msg_size);

/** Cancel a running update (e.g. connection lost). */
void ota_abort(void);

/**
 * If this firmware still waits for confirmation: confirm it once it has run `min_ms` and
 * `healthy()` returns true (checked every few seconds). If that has not happened after
 * `max_ms`, restart, so the bootloader returns to the previous firmware.
 */
void ota_confirm_when(bool (*healthy)(void), uint32_t min_ms, uint32_t max_ms);

typedef struct {
    char running[17];        // partition label, e.g. "ota_0"
    char version[33];        // running version
    const char *state;       // "valid", "pending" (not confirmed yet), "unknown"
    char other[17];          // label of the other app slot
    char other_version[33];  // version in it, "" if empty or invalid
    bool rollback_possible;  // the other slot holds a valid firmware to return to
    bool rollback_supported; // built with bootloader rollback (the bootloader must match)
    bool busy;               // an update is running
} ota_status_t;

void ota_get_status(ota_status_t *out);

#ifdef __cplusplus
}
#endif
