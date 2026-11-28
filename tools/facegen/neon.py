# SPDX-License-Identifier: GPL-3.0-or-later
"""Neon sign style: glass tube in strong colour on a dark wall.

Two shape sets:
  * "classic": the shared curved digit shapes as one tube, slightly irregular like hand-bent
    glass, with a glossy highlight and uneven brightness along the tube.
  * "retro": playful outline tubes - the tube follows the contour of a bold block digit (outer
    and inner walls, holes included), breaks at a few points where both tube ends finish in a
    small hollow ring, every digit slightly tilted, optionally each digit in its own colour.
The glow stays close to the tube so the glass reads as a solid object."""

from __future__ import annotations

import colorsys

import numpy as np
from PIL import Image

from common import (blur, col, digit_strokes, dot_mask, glow, parse_color, rounded_path,
                    stroke_mask, to_image, tonemap, transform, wobble)

NAME = "neon"
PARAMS = {
    "color": (255, 40, 170),
    "background": (26, 22, 28),
    "stroke": 5.5,  # tube diameter at 135 px panel width
    "glow": 1.0,
    "wall": 0.10,  # wall texture strength
    "shapes": "classic",  # "classic" or "retro"
    "rainbow": False,  # every digit in its own colour (overrides color)
    "wobble": 0.008,  # hand-bent irregularity
    "gloss": 0.55,  # highlight on the glass (classic)
    "letter": 0.26,  # retro: width of the block letter whose outline the tube follows (box width)
}

# Retro skeletons: centre lines of bold block digits in unit coordinates (rounded by
# rounded_path, then thickened to `letter`; the tube runs along the outline).
_RETRO = {
    0: [[(0.20, 0.10), (0.80, 0.10), (0.80, 0.90), (0.20, 0.90), (0.20, 0.10)]],
    1: [[(0.28, 0.22), (0.52, 0.10), (0.52, 0.90)], [(0.26, 0.90), (0.78, 0.90)]],
    2: [[(0.20, 0.16), (0.24, 0.10), (0.80, 0.10), (0.80, 0.50), (0.20, 0.50), (0.20, 0.90),
         (0.82, 0.90)]],
    3: [[(0.18, 0.10), (0.80, 0.10), (0.80, 0.90), (0.18, 0.90)], [(0.40, 0.50), (0.80, 0.50)]],
    4: [[(0.62, 0.10), (0.18, 0.62), (0.86, 0.62)], [(0.66, 0.36), (0.66, 0.92)]],
    5: [[(0.82, 0.10), (0.20, 0.10), (0.20, 0.48), (0.80, 0.48), (0.80, 0.90), (0.18, 0.90)]],
    6: [[(0.78, 0.10), (0.20, 0.10), (0.20, 0.90), (0.80, 0.90), (0.80, 0.50), (0.20, 0.50)]],
    7: [[(0.18, 0.10), (0.82, 0.10), (0.48, 0.92)]],
    8: [[(0.20, 0.10), (0.80, 0.10), (0.80, 0.90), (0.20, 0.90), (0.20, 0.10)],
        [(0.20, 0.50), (0.80, 0.50)]],
    9: [[(0.80, 0.50), (0.20, 0.50), (0.20, 0.10), (0.80, 0.10), (0.80, 0.90), (0.22, 0.90)]],
}
# One break per digit in the outer outline: (skeleton stroke, position along it 0..1). The tube
# ends there; one end finishes in a small hollow ring (one ring per continuous tube).
_BREAKS = {0: (0, 0.40), 1: (0, 0.62), 2: (0, 0.30), 3: (0, 0.62), 4: (0, 0.30),
           5: (0, 0.70), 6: (0, 0.30), 7: (0, 0.55), 8: (0, 0.62), 9: (0, 0.40)}
_TILT = (-3.0, 2.5, -1.5, 3.0, -2.5, 1.5, -3.5, 2.0, -1.0, 2.5)  # degrees per digit (retro)


def _color(d, p):
    if p["rainbow"]:
        r, g, b = colorsys.hsv_to_rgb((d / 10 + 0.95) % 1.0, 0.85, 1.0)
        return int(r * 255), int(g * 255), int(b * 255)
    return parse_color(p["color"])


def _wall(size, s, p):
    w, h = size
    rng = np.random.default_rng(20261127)  # the same texture on every glyph
    noise = blur(rng.random((h, w), dtype=np.float32), 1.2 * s)
    img = np.zeros((h, w, 3), np.float32) + col(parse_color(p["background"]))
    return img * (1 + p["wall"] * (noise - 0.5) * 4)[..., None]


def _point_at(stroke, t):
    """Point and unit direction at arc-length fraction t along a polyline (pixel coords)."""
    pts = np.asarray(stroke, dtype=np.float64)
    seg = np.hypot(*np.diff(pts, axis=0).T)
    target = t * seg.sum()
    i = int(np.searchsorted(np.cumsum(seg), target))
    i = min(i, len(seg) - 1)
    before = seg[:i].sum()
    f = (target - before) / seg[i] if seg[i] else 0.0
    p = pts[i] + (pts[i + 1] - pts[i]) * f
    dvec = (pts[i + 1] - pts[i]) / (seg[i] or 1.0)
    return p, dvec


def _render_retro(d, size, s, p, img, color):
    w, h = size
    box = (22 * s, 34 * s, w - 22 * s, h - 34 * s)
    x0, y0, x1, y1 = box
    skel = [rounded_path(st, 0.08) for st in _RETRO[d]]
    skel = transform(skel, 1.0 - 0.03 * (d % 3), angle_deg=_TILT[d])
    skel = wobble(skel, p["wobble"] * 0.6, seed=300 + d)
    letter = p["letter"] * (x1 - x0)
    t = p["stroke"] * 0.55 * s  # tube diameter (thinner than classic)

    def outline(width):
        return np.clip(stroke_mask(size, skel, box, letter + width) -
                       stroke_mask(size, skel, box, letter - width), 0, 1)

    tube, core = outline(t), outline(t * 0.35)
    px = [[(x0 + u * (x1 - x0), y0 + v * (y1 - y0)) for u, v in st] for st in skel]
    idx, pos = _BREAKS[d]
    centre, dvec = _point_at(px[idx], pos)
    normal = np.array([-dvec[1], dvec[0]])
    mid = np.array([(x0 + x1) / 2, (y0 + y1) / 2])
    # the break sits on the outer wall: the side farther from the digit's centre
    on_wall = max((centre + normal * letter / 2, centre - normal * letter / 2),
                  key=lambda q: np.hypot(*(q - mid)))
    ring_r = t * 2.2
    half_gap = ring_r * 2.6
    cut = dot_mask(size, *on_wall, half_gap)
    # ring at the end on the -dvec side, touching the tube end and lying inside the gap
    end = on_wall - dvec * half_gap
    c = end + dvec * ring_r
    ring = np.clip(dot_mask(size, *c, ring_r + t / 2) - dot_mask(size, *c, ring_r - t / 2), 0, 1)
    tube = np.maximum(tube * (1 - cut), ring)
    core = np.maximum(core * (1 - cut),
                      np.clip(dot_mask(size, *c, ring_r + t * 0.18) -
                              dot_mask(size, *c, ring_r - t * 0.18), 0, 1))

    img += blur(tube, 14 * s)[..., None] * col(color) * 1.3 * p["glow"]  # radiation on the wall
    img += blur(tube, 4 * s)[..., None] * col(color) * 1.6 * p["glow"]
    img += glow(tube, s * 0.5, color, 0.6 * p["glow"], core=color)
    img += core[..., None] * col((255, 248, 252)) * 0.9
    return to_image(tonemap(img, 1.6))


def render(d: int | None, size=(135, 240), **params) -> Image.Image:
    p = {**PARAMS, **params}
    w, h = size
    s = w / 135.0
    img = _wall(size, s, p)
    if d is None:
        return to_image(img)
    color = _color(d, p)
    if p["shapes"] == "retro":
        return _render_retro(d, size, s, p, img, color)

    box = (22 * s, 36 * s, w - 22 * s, h - 36 * s)
    strokes = wobble(digit_strokes(d), p["wobble"], seed=300 + d)
    stroke = p["stroke"] * s
    tube = stroke_mask(size, strokes, box, stroke)
    shadow = blur(np.roll(tube, (round(5 * s), round(3 * s)), axis=(0, 1)), 2.5 * s)
    img *= (1 - 0.6 * shadow)[..., None]

    # gas brightness is never perfectly even along a hand-made tube
    rnd = np.random.default_rng(400 + d).random((h, w), dtype=np.float32)
    lit = tube * np.clip(0.82 + 0.36 * blur(rnd, 9 * s), 0.7, 1.05)
    img += blur(lit, 22 * s)[..., None] * col(color) * 1.0 * p["glow"]  # light on the wall
    img += glow(lit, s * 0.8, color, 0.8 * p["glow"], core=(255, 215, 240))

    # glossy highlight: a thin bright line along the upper-left side of the tube
    if p["gloss"] > 0:
        inner = stroke_mask(size, strokes, box, stroke * 0.28)
        off = max(1, round(stroke * 0.22))
        hi = np.roll(inner, (-off, -off), axis=(0, 1)) * tube
        img += (blur(hi, 0.4 * s) * p["gloss"])[..., None] * col((255, 255, 255))
    return to_image(tonemap(img))
