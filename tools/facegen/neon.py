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

from common import (COLON, LETTERS, SIGNS, anchored_digit_strokes, blur, blur_float, col,
                    colon_strokes, dot_mask, letter_box, letter_strokes, parse_color,
                    polygon_mask, rounded_path, stroke_mask, to_image, transform, wobble)

NAME = "neon"
PARAMS = {
    "color": (255, 40, 170),
    "background": (12, 10, 14),
    "stroke": 5.5,  # tube diameter at 135 px panel width
    "glow": 1.0,
    "wall": 0.06,  # wall texture strength
    "shapes": "classic",  # "classic" or "retro"
    "rainbow": False,  # every digit in its own colour (overrides color)
    "wobble": 0.004,  # hand-bent irregularity
    "gloss": 0.35,  # highlight on the glass (classic)
    "letter": 0.26,  # retro: width of the block letter whose outline the tube follows (box width)
    "halo": 0.40,  # brightness of the halo next to the tube (tube = 0.78)
    "halo_width": 1.0,  # reach of the halo
    "dither": True,
    "breaks": True,  # retro: tubes end in gaps with small rings (False = closed outlines)
}

# Retro skeletons: centre lines of bold block digits in unit coordinates (rounded by
# rounded_path, then thickened to `letter`; the tube runs along the outline).
_RETRO = {
    0: [[(0.20, 0.10), (0.80, 0.10), (0.80, 0.90), (0.20, 0.90), (0.20, 0.10)]],
    1: [[(0.28, 0.22), (0.52, 0.10), (0.52, 0.90)], [(0.26, 0.90), (0.78, 0.90)]],
    2: [[(0.20, 0.16), (0.24, 0.10), (0.80, 0.10), (0.80, 0.50), (0.20, 0.50), (0.20, 0.90),
         (0.82, 0.90)]],
    3: [[(0.18, 0.10), (0.80, 0.10), (0.80, 0.90), (0.18, 0.90)], [(0.40, 0.50), (0.80, 0.50)]],
    4: [[(0.70, 0.94), (0.70, 0.06), (0.08, 0.66), (0.92, 0.66)]],
    5: [[(0.82, 0.10), (0.20, 0.10), (0.20, 0.48), (0.80, 0.48), (0.80, 0.90), (0.18, 0.90)]],
    6: [[(0.78, 0.10), (0.20, 0.10), (0.20, 0.90), (0.80, 0.90), (0.80, 0.50), (0.20, 0.50)]],
    7: [[(0.18, 0.10), (0.82, 0.10), (0.48, 0.92)]],
    8: [[(0.20, 0.10), (0.80, 0.10), (0.80, 0.90), (0.20, 0.90), (0.20, 0.10)],
        [(0.20, 0.50), (0.80, 0.50)]],
    9: [[(0.80, 0.50), (0.20, 0.50), (0.20, 0.10), (0.80, 0.10), (0.80, 0.90), (0.22, 0.90)]],
}
# Breaks: one per continuous tube (the outer outline and every hole outline). Each entry is
# (skeleton stroke, position along it 0..1, target point in unit coordinates): the break sits on
# the wall closer to the target - a point outside the digit for the outer tube, the centre of a
# hole for an inner tube. Breaks sit in the middle of long straight walls (rings need room).
# The tube ends there and one end finishes in a small hollow ring.
_OUT = {"l": (-1.0, 0.5), "r": (2.0, 0.5), "t": (0.5, -1.0), "b": (0.5, 2.0)}
_BREAKS = {
    0: [(0, 0.40, _OUT["r"]), (0, 0.88, (0.5, 0.5))],
    1: [(0, 0.62, _OUT["l"])],
    2: [(0, 0.30, _OUT["t"])],
    3: [(0, 0.62, _OUT["r"])],
    4: [(0, 0.10, _OUT["r"]), (0, 0.90, (0.45, 0.55))],
    5: [(0, 0.70, _OUT["r"])],
    6: [(0, 0.30, _OUT["l"]), (0, 0.72, (0.5, 0.70))],
    7: [(0, 0.55, _OUT["r"])],
    8: [(0, 0.81, _OUT["l"]), (0, 0.06, (0.5, 0.30)), (0, 0.56, (0.5, 0.70))],
    9: [(0, 0.75, _OUT["r"]), (0, 0.30, (0.5, 0.30))],
}
_TILT = (-3.0, 2.5, -1.5, 3.0, -2.5, 1.5, -3.5, 2.0, -1.0, 2.5)  # degrees per digit (retro)


def _color(d, p):
    if p["rainbow"]:
        d = 0 if d in SIGNS else d
        r, g, b = colorsys.hsv_to_rgb((d / 10 + 0.95) % 1.0, 1.0, 1.0)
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


def _neon_light(img, tube, core, s, color, p):
    """Light of a neon tube: a sharp tube body in pure (fully saturated) colour, a halo of the same
    colour that is brightest at the tube and fades out completely, and a core lightened towards
    white. The displays show the darkest steps clearly brighter than a monitor, so the halo must
    approach black smoothly (no plateau, no Gaussian edge)."""
    c = col(color)
    halo = np.zeros_like(tube)
    for sigma, weight in ((2.0, 0.45), (4.5, 0.33), (9.0, 0.22)):  # close to exponential
        g = blur_float(tube, sigma * p["halo_width"] * s)
        halo += weight * g / max(float(g.max()), 1e-6)
    halo = halo * halo / (halo + 0.10) * 1.10  # quadratic towards black
    img = img + (halo * p["halo"])[..., None] * c * p["glow"]
    img = img * (1 - tube[..., None]) + tube[..., None] * c * 0.78
    core_c = 1 - (1 - c) * 0.38  # tube colour lightened towards white, hue kept
    img = img * (1 - core[..., None]) + core[..., None] * core_c
    return img


def _render_retro(d, size, s, p, img, color):
    w, h = size
    box = (22 * s, 34 * s, w - 22 * s, h - 34 * s)
    x0, y0, x1, y1 = box
    if d in SIGNS:  # colon: two closed rings
        skel, breaks = colon_strokes(), []
    else:
        skel = [rounded_path(st, 0.08) for st in _RETRO[d]]
        skel = transform(skel, 1.0 - 0.03 * (d % 3), angle_deg=_TILT[d])
        skel = wobble(skel, p["wobble"] * 0.6, seed=300 + d)
        breaks = _BREAKS[d]
    letter = p["letter"] * (x1 - x0)
    t = p["stroke"] * 0.55 * s  # tube diameter (thinner than classic)

    def outline(width):
        return np.clip(stroke_mask(size, skel, box, letter + width) -
                       stroke_mask(size, skel, box, letter - width), 0, 1)

    if d in LETTERS:  # too small for outlines: a single tube
        tube, core = (stroke_mask(size, letter_strokes(d), letter_box(size), f * t)
                      for f in (1.2, 0.45))
    else:
        tube, core = outline(t), outline(t * 0.35)
    px = [[(x0 + u * (x1 - x0), y0 + v * (y1 - y0)) for u, v in st] for st in skel]
    outer_ring_r = t * 1.3  # radius of the ring's centre line
    outer_gap = 2 * outer_ring_r + t * 1.6  # outer tubes: the ring sits in the gap
    inner_ring_r = t * 1.1
    inner_gap = t * 1.1  # holes are small: a short gap, the ring hangs into the hole
    cut = np.zeros((h, w), np.float32)
    rings = np.zeros((h, w), np.float32)
    ring_core = np.zeros((h, w), np.float32)
    for idx, pos, (tu, tv) in (breaks if p["breaks"] else []):
        inner = (tu, tv) not in _OUT.values()
        ring_r = inner_ring_r if inner else outer_ring_r
        half_gap = inner_gap if inner else outer_gap
        centre, dvec = _point_at(px[idx], pos)
        normal = np.array([-dvec[1], dvec[0]])
        target = np.array([x0 + tu * (x1 - x0), y0 + tv * (y1 - y0)])
        on_wall = min((centre + normal * letter / 2, centre - normal * letter / 2),
                      key=lambda q: np.hypot(*(q - target)))
        # cut only this wall: a short rectangle along the tube (square ends, so the tube really
        # ends at `a`); other tubes stay intact
        a, b = on_wall - dvec * half_gap, on_wall + dvec * half_gap
        n_out = (on_wall - centre) / max(np.hypot(*(on_wall - centre)), 1e-6)
        wn = n_out * t * 1.3
        cut = np.maximum(cut, polygon_mask(size, [[tuple(a - wn), tuple(b - wn),
                                                   tuple(b + wn), tuple(a + wn)]]))
        # the ring hangs off the tube end on the outside: its centre line passes through `a`
        u = dvec * 0.55 + n_out * 0.85
        c = a + u / np.hypot(*u) * ring_r
        rings = np.maximum(rings, np.clip(dot_mask(size, *c, ring_r + t / 2) -
                                          dot_mask(size, *c, ring_r - t / 2), 0, 1))
        ring_core = np.maximum(ring_core, np.clip(dot_mask(size, *c, ring_r + t * 0.18) -
                                                  dot_mask(size, *c, ring_r - t * 0.18), 0, 1))
    tube = np.maximum(tube * (1 - cut), rings)
    core = np.maximum(core * (1 - cut), ring_core)

    img = _neon_light(img, tube, core, s, color, p)
    return to_image(np.clip(img, 0, 1))


def render(d: int | str | None, size=(135, 240), **params) -> Image.Image:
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
    strokes, stroke, seed = colon_strokes(), 2.4 * p["stroke"] * s, 410
    if d in LETTERS:
        strokes, stroke, box = letter_strokes(d), 0.8 * p["stroke"] * s, letter_box(size)
    elif d != COLON:
        strokes = wobble(anchored_digit_strokes(d), p["wobble"], seed=300 + d)
        stroke, seed = p["stroke"] * s, 400 + d
    tube = stroke_mask(size, strokes, box, stroke)
    shadow = blur(np.roll(tube, (round(5 * s), round(3 * s)), axis=(0, 1)), 2.5 * s)
    img *= (1 - 0.6 * shadow)[..., None]

    # gas brightness is never perfectly even along a hand-made tube
    rnd = np.random.default_rng(seed).random((h, w), dtype=np.float32)
    lit = tube * np.clip(0.85 + 0.30 * blur(rnd, 9 * s), 0.75, 1.05)
    core = stroke_mask(size, strokes, box, stroke * (0.6 if d == COLON else 0.32))
    img = _neon_light(img, lit, core, s, color, p)

    # glossy highlight: a thin bright line along the upper-left side of the tube
    if p["gloss"] > 0:
        off = max(1, round(stroke * 0.22))
        hi = np.roll(core, (-off, -off), axis=(0, 1)) * tube
        img += (blur(hi, 0.4 * s) * p["gloss"])[..., None] * col((255, 255, 255))
    return to_image(np.clip(img, 0, 1))
