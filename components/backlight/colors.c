// SPDX-License-Identifier: GPL-3.0-or-later
#include "bl_colors.h"

// Home Assistant frontend, computeDefaultFavoriteColors() in src/data/light.ts: 2000, 3500, 5000
// and 6500 K as RGB, then four fixed colours. It has no yellow, green and cyan: these are ours.
const char *const BL_COLOR_NAMES[BL_COLOR_COUNT] = {
    "Orange", "Light orange", "Warm white", "White", "Blue", "Purple",
    "Pink",   "Red",          "Yellow",     "Green", "Cyan",
};
const int32_t BL_COLOR_VALUES[BL_COLOR_COUNT] = {
    0xFF890E, 0xFFC18D, 0xFFE4CE, 0xFFFEFA, 0x7FACFF, 0xD796FF,
    0xFF9EF3, 0xFF6E54, 0xFFC000, 0x00FF00, 0x00FFFF,
};
