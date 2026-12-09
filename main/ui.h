// SPDX-License-Identifier: GPL-3.0-or-later
// User interface task: clock and settings menu on the displays, see ui.c.

#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "input.h"

/** Start the UI task (needs display, faceview and settings initialised). */
esp_err_t ui_start(void);

/** True while the night levels apply (night.bright / night.led instead of the day levels). */
bool ui_is_night(void);

/** Button gesture from the input task (queued, handled by the UI task). */
void ui_input(const input_event_t *ev);
