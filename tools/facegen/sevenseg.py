# SPDX-License-Identifier: GPL-3.0-or-later
"""7-segment style: LED segments with faint unlit ghost segments, or a reflective LCD look
(dark segments with a shadow on a light background) with lcd=true."""

from __future__ import annotations

import numpy as np
from PIL import Image

from common import (COLON, LETTERS, blur, col, colon_squares, glow, letter_box, letter_strokes,
                    parse_color, polygon_mask, stroke_mask, to_image, tonemap)
from segments import SEVEN_DIGITS, seven_segments

NAME = "sevenseg"
PARAMS = {
    "color": (255, 34, 22),  # LED: lit colour, LCD: segment colour
    "background": (5, 5, 5),
    "ghost": 0.07,  # visibility of unlit segments
    "thickness": 15.0,  # segment thickness at 135 px panel width
    "gap": 2.0,
    "skew": 0.08,  # italic slant
    "glow": 0.6,
    "lcd": False,
    "margin_x": 22.0,  # space left/right of the digit at 135 px panel width
    "margin_y": 34.0,  # space above/below the digit
    "center_one": False,  # draw the 1 in the middle instead of on the right
}


def _lit_mask(size, segs, d, center_one=False):
    names = SEVEN_DIGITS[d] if d is not None else ""
    if not names:
        return np.zeros((size[1], size[0]), np.float32)
    polys = [segs[n] for n in names]
    if d == 1 and center_one:
        xs = [x for poly in polys for x, _ in poly]
        dx = size[0] / 2 - (min(xs) + max(xs)) / 2
        polys = [[(x + dx, y) for x, y in poly] for poly in polys]
    return polygon_mask(size, polys)


def render(d: int | str | None, size=(135, 240), **params) -> Image.Image:
    p = {**PARAMS, **params}
    w, h = size
    s = w / 135.0
    mx, my = p["margin_x"] * s, p["margin_y"] * s
    box = (mx, my, w - mx, h - my)
    segs = seven_segments(box, p["thickness"] * s, p["gap"] * s, p["skew"])
    color = parse_color(p["color"])
    every = polygon_mask(size, segs.values())
    lit = (polygon_mask(size, colon_squares(box, 1.15 * p["thickness"] * s, p["skew"]))
           if d == COLON
           else stroke_mask(size, letter_strokes(d), letter_box(size), 0.45 * p["thickness"] * s)
           if d in LETTERS else _lit_mask(size, segs, d, p["center_one"]))
    img = np.zeros((h, w, 3), np.float32) + col(parse_color(p["background"]))
    if p["lcd"]:
        shadow = blur(np.roll(lit, (round(3 * s), round(3 * s)), axis=(0, 1)), 1.5 * s)
        img = img * (1 - 0.35 * shadow - p["ghost"] * every)[..., None]
        img = img * (1 - lit[..., None]) + lit[..., None] * col(color)
        return to_image(img)
    img += every[..., None] * col(color) * p["ghost"]
    core = tuple(min(255, c + 45) for c in color)
    if p["glow"] <= 0:  # flat segments: exact colours, no light model
        return to_image(img * (1 - lit[..., None]) + lit[..., None] * col(color))
    img += glow(lit, s * 0.7, color, p["glow"], core=core)
    return to_image(tonemap(img))
