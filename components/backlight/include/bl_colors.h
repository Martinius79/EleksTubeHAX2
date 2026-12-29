// SPDX-License-Identifier: GPL-3.0-or-later
// The named colours of the on-device menu and of the colour selects in Home Assistant.

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BL_COLOR_COUNT 11

/**
 * Names and values (0xRRGGBB) belong together by index. The first eight are the default colours
 * of the light dialog in Home Assistant, so a colour picked there has its name in the menu.
 * Orange and Red are also the defaults of led.color and led.color2 (config_items.c).
 */
extern const char *const BL_COLOR_NAMES[BL_COLOR_COUNT];
extern const int32_t BL_COLOR_VALUES[BL_COLOR_COUNT];

#ifdef __cplusplus
}
#endif
