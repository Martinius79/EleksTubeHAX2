# SPDX-License-Identifier: GPL-3.0-or-later
"""Varisymbol style: 14-segment gas-discharge display in the manner of the Telefunken
Varisymbol - glowing orange bars, unlit segments visible as thin lines, warm light filling
the cell. Rendered from segment geometry only (segments.py)."""

from __future__ import annotations

import numpy as np
from PIL import Image

from common import (COLON, LETTERS, blur, col, colon_strokes, glow, letter_box, letter_strokes,
                    parse_color, stroke_mask, to_image, tonemap)
from segments import CURSOR, FOURTEEN_DIGITS, FOURTEEN_SEGMENTS, fourteen_strokes

NAME = "varisymbol"
PARAMS = {
    "dither": True,  # dark gradients without visible bands on RGB565
    "color": (255, 118, 18),  # discharge colour
    "unlit": (120, 104, 98),  # thin lines of the unlit segments
    "background": (7, 4, 3),
    "stroke": 6.0,  # lit segment width at 135 px panel width
    "glow": 1.0,  # glow strength
    "core": (255, 196, 120),  # hottest part of the bars
    "fill": 2.2,  # light reflected inside the cell
    "fill_color": None,  # colour of that light (None = discharge colour)
    "fill_radius": 45.0,  # how far it spreads (px at 135 wide)
    "exposure": 1.4,  # overall brightness / contrast of the light
    "bar_boost": 0.0,  # extra brightness of the bars themselves
    "center_gap": 0.07,  # free space in the middle (fraction of the digit width)
    "cursor": True,  # the small chevron below the digit
}


def render(d: int | str | None, size=(135, 240), **params) -> Image.Image:
    p = {**PARAMS, **params}
    w, h = size
    s = w / 135.0
    box = (17 * s, 24 * s, w - 17 * s, h - 32 * s)
    color = parse_color(p["color"])

    img = np.zeros((h, w, 3), np.float32) + col(parse_color(p["background"]))
    aspect = (box[3] - box[1]) / (box[2] - box[0])
    gap = p["center_gap"]
    lines = stroke_mask(size, fourteen_strokes(FOURTEEN_SEGMENTS, gap, aspect), box, 0.9 * s)
    if p["cursor"]:
        lines = np.maximum(lines, stroke_mask(size, CURSOR, box, 1.1 * s))
    if d is None:
        lit = np.zeros((h, w), np.float32)
    elif d == COLON:
        lit = stroke_mask(size, colon_strokes(), box, 2.2 * p["stroke"] * s)
    elif d in LETTERS:
        lit = stroke_mask(size, letter_strokes(d), letter_box(size), 0.8 * p["stroke"] * s)
    else:
        lit = stroke_mask(size, fourteen_strokes(FOURTEEN_DIGITS[d], gap, aspect), box,
                          p["stroke"] * s)
    fill = blur(lit, p["fill_radius"] * s)  # light reflected inside the cell
    fill_c = parse_color(p["fill_color"]) if p["fill_color"] is not None else color
    img += fill[..., None] * col(fill_c) * p["fill"] * p["glow"]
    near_light = blur(lit, 10 * s)
    img += (lines * (0.22 + 2.5 * near_light))[..., None] * col(parse_color(p["unlit"]))
    img += glow(lit, s, color, p["glow"], core=parse_color(p["core"]))
    img += lit[..., None] * col(parse_color(p["core"])) * p["bar_boost"]
    return to_image(tonemap(img, p["exposure"]))
