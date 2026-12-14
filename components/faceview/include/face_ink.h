// SPDX-License-Identifier: GPL-3.0-or-later
// Main colour of the digits of a clock face, found from the pixels of one glyph. Signs the face
// has no glyph for (colon, AM, PM) are drawn in it. Pure, host-tested.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FACE_INK_STEPS 16

typedef struct {
    bool started;
    uint8_t bg[3]; // first pixel (a corner): the background
    uint32_t total;
    struct {
        uint32_t n, sum[3];
    } step[FACE_INK_STEPS]; // pixels by their distance from the background
} face_ink_t;

/** Add `n` pixels (RGB565 big-endian) of the glyph, from the top left. Start with a zeroed struct.
 */
void face_ink_add(face_ink_t *ink, const uint8_t *px, size_t n);

/** Mean colour (RGB565) of the pixels that differ most from the background; white if none do. */
uint16_t face_ink_color(const face_ink_t *ink);

#ifdef __cplusplus
}
#endif
