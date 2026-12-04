// SPDX-License-Identifier: GPL-3.0-or-later
// Factory reset (P5.6, D-025): every setting back to its default, optionally the stored faces
// erased. The board profile and the firmware stay.

#pragma once

#include <stdbool.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** How long the mode button must be held from power-on to reset the settings. */
#define FACTORY_HOLD_MS 10000

/**
 * Reset all settings (WiFi, password, name, ...) to their defaults and write them; with `faces`
 * also format the face storage. Does not restart - the caller does that afterwards.
 */
esp_err_t factory_reset(bool faces);

#ifdef __cplusplus
}
#endif
