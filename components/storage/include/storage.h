// SPDX-License-Identifier: GPL-3.0-or-later
// LittleFS on the `storage` partition (clock faces, later also uploads).

#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define STORAGE_BASE  "/storage"
#define STORAGE_FACES STORAGE_BASE "/faces"

/**
 * Mount the storage partition. Never formats: an unreadable file system may hold a backup or
 * recoverable faces, so formatting stays an explicit action (P4.8).
 */
esp_err_t storage_mount(void);

typedef struct {
    bool mounted;
    size_t total; // bytes, 0 when not mounted
    size_t used;
} storage_info_t;

/** Mount state and space of the storage partition. */
void storage_get_info(storage_info_t *info);

/**
 * Erase the storage partition and mount the empty file system (deletes every stored face).
 * Works on a mounted and on an unreadable partition. Files must not be open.
 */
esp_err_t storage_format(void);

#ifdef __cplusplus
}
#endif
