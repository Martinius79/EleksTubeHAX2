// SPDX-License-Identifier: GPL-3.0-or-later
// Clock mode: shows the time on the six displays (until the mode manager of P3.6/P3.8).

#pragma once

#include "esp_err.h"
#include "input.h"

/** Start the clock task (needs display, faceview and settings initialised). */
esp_err_t clock_mode_start(void);

/** Button gestures while the clock is shown. */
void clock_mode_input(const input_event_t *ev);
