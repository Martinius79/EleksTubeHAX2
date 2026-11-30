// SPDX-License-Identifier: GPL-3.0-or-later
// LittleFS on the `storage` partition (clock faces, later also uploads).

#pragma once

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

#ifdef __cplusplus
}
#endif
