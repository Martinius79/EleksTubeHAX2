// SPDX-License-Identifier: GPL-3.0-or-later
// Main colour of the digits of a clock face (see face_ink.h).

#include "face_ink.h"

#include <stdlib.h>

void face_ink_add(face_ink_t *ink, const uint8_t *px, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        uint16_t v = (uint16_t)(px[2 * i] << 8 | px[2 * i + 1]);
        const uint8_t c[3] = {(uint8_t)((v >> 11) * 255 / 31), (uint8_t)((v >> 5 & 63) * 255 / 63),
                              (uint8_t)((v & 31) * 255 / 31)};
        if (!ink->started) {
            ink->started = true;
            for (int k = 0; k < 3; k++) {
                ink->bg[k] = c[k];
            }
        }
        int dist = 0;
        for (int k = 0; k < 3; k++) {
            dist += abs(c[k] - ink->bg[k]);
        }
        int step = dist * FACE_INK_STEPS / (3 * 255 + 1);
        ink->step[step].n++;
        for (int k = 0; k < 3; k++) {
            ink->step[step].sum[k] += c[k];
        }
        ink->total++;
    }
}

uint16_t face_ink_color(const face_ink_t *ink)
{
    // the farthest step, ignoring a few stray pixels (reflections, noise)
    int top = FACE_INK_STEPS - 1;
    for (uint32_t seen = 0; top > 0; top--) {
        seen += ink->step[top].n;
        if (seen > ink->total / 200) {
            break;
        }
    }
    if (top == 0) {
        return 0xFFFF;
    }
    uint32_t n = 0;
    uint64_t sum[3] = {0};
    for (int i = (top * 3 + 4) / 5; i < FACE_INK_STEPS; i++) {
        n += ink->step[i].n;
        for (int k = 0; k < 3; k++) {
            sum[k] += ink->step[i].sum[k];
        }
    }
    uint32_t r = (uint32_t)(sum[0] / n), g = (uint32_t)(sum[1] / n), b = (uint32_t)(sum[2] / n);
    return (uint16_t)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3);
}
