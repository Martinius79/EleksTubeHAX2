# SPDX-License-Identifier: GPL-3.0-or-later
"""Minimal flat clock face: digits with anti-aliased strokes on a plain background.

Small and fast to decode - the amber preset is the fallback face embedded in the firmware, so
the clock can always show the time even with an empty or damaged face storage.
"""

from __future__ import annotations

import numpy as np
from PIL import Image

from common import (COLON, LETTERS, col, colon_strokes, digit_strokes, letter_box, letter_strokes,
                    parse_color, stroke_mask, to_image)

NAME = "minimal"
PARAMS = {
    "color": (255, 176, 64),  # warm amber
    "background": (0, 0, 0),
    "stroke": 7.0,  # stroke width at 135 px panel width
}


def render(d: int | str | None, size=(135, 240), **params) -> Image.Image:
    """Digit d, a sign (common.SIGNS), or d=None for a blank glyph."""
    p = {**PARAMS, **params}
    w, h = size
    s = w / 135.0
    box = (18 * s, 28 * s, w - 18 * s, h - 28 * s)
    bg = col(parse_color(p["background"]))
    img = np.zeros((h, w, 3), np.float32) + bg
    if d is not None:
        strokes, width = ((colon_strokes(), 2.4 * p["stroke"]) if d == COLON
                          else (letter_strokes(d), 0.85 * p["stroke"]) if d in LETTERS
                          else (digit_strokes(d), p["stroke"]))
        box = letter_box(size) if d in LETTERS else box
        mask = stroke_mask(size, strokes, box, width * s)[..., None]
        img = img * (1 - mask) + mask * col(parse_color(p["color"]))
    return to_image(img)
