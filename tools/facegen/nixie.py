# SPDX-License-Identifier: GPL-3.0-or-later
"""Procedural nixie-tube clock face generator.

Renders digits 0-9 as glowing cathode wires inside a tube with a hexagonal anode mesh and dim
unlit cathodes behind. Everything is drawn from geometry in this file - no source images - so
the output is an original work.

    python tools/facegen/facegen.py render nixie -o out/nixie [--size 80x160] [--montage]
"""

from __future__ import annotations

import math

import numpy as np
from PIL import Image, ImageDraw

from common import (COLON, LETTERS, SIGNS, SS, anchored_digit_strokes, blur, blur_float, col,
                    colon_strokes, dot_mask, downsample, letter_box, letter_strokes, parse_color,
                    rect_mask, stack_depth, stroke_mask, to_image, transform, wobble)

NAME = "nixie"
PARAMS = {
    "dither": True,  # dark gradients without visible bands on RGB565
    "mesh": (255, 70, 40),  # tint of the anode wires catching the light
    "cathodes": (160, 44, 58),  # unlit cathodes behind the lit one (violet-red metal)
    "core": (254, 238, 178),  # the wire itself (hot, measured)
    "leads": (170, 120, 255),  # violet glow points at the cathode lead-ins
    "rods": (120, 96, 88),  # support rods
    "frame": False,  # drawn glass, mica plates and rods (the clocks have real glass tubes)
    "reflection": 0.22,  # highlights on the drawn glass (frame only)
    "depth": 0.6,  # blur of the cathodes behind the lit one (px at 135 wide)
    "wobble": 0.007,  # hand-bent wire irregularity (unit box)
    "jump": 0.05,  # size difference front/back of the cathode stack
    "lead_metal": (150, 120, 110),  # lead wires from the support points to the cathode
    "wire": 3.3,  # lit cathode wire width at 135 px panel width
    "gas_level": 0.40,  # base glow of the gas where the wire light does not reach
    "vignette": 0.35,  # darker towards the tube walls
}


# Gas light colour by light-field value, measured from a reference photo (distance to the wire
# grows from right to left): orange-red next to the wire, deep red, then violet-tinted far away.
_RAMP = ((0.00, (6, 1, 2)), (0.12, (46, 6, 8)), (0.25, (78, 10, 14)), (0.40, (102, 13, 14)),
         (0.55, (122, 14, 6)), (0.70, (150, 21, 6)), (0.82, (176, 28, 8)), (0.92, (192, 40, 13)),
         (1.00, (216, 74, 31)))


def _ramp(field: np.ndarray) -> np.ndarray:
    xs = np.array([f for f, _ in _RAMP], np.float32)
    out = np.zeros(field.shape + (3,), np.float32)
    for c in range(3):
        out[..., c] = np.interp(field, xs, np.array([rgb[c] for _, rgb in _RAMP],
                                                    np.float32)) / 255.0
    return out


def hex_mesh(size, cell, line, region):
    w, h = size
    im = Image.new("L", (w * SS, h * SS), 0)
    dr = ImageDraw.Draw(im)
    r = cell * SS
    dx, dy = math.sqrt(3) * r, 1.5 * r
    rows, cols = int(h * SS / dy) + 3, int(w * SS / dx) + 3
    for row in range(-1, rows):
        for c in range(-1, cols):
            cx = c * dx + (dx / 2 if row % 2 else 0)
            cy = row * dy
            pts = [(cx + r * math.cos(math.radians(30 + 60 * k)),
                    cy + r * math.sin(math.radians(30 + 60 * k))) for k in range(7)]
            dr.line(pts, fill=255, width=max(1, round(line * SS)))
    return downsample(im, size) * rect_mask(size, region, 6)


def render(d: int | str | None, size=(135, 240), **params) -> Image.Image:
    """Digit d or a sign (common.SIGNS) lit, or d=None for a blank (unlit) tube."""
    prm = {k: parse_color(v) if isinstance(PARAMS[k], tuple) else v
           for k, v in {**PARAMS, **params}.items()}
    w, h = size
    s = w / 135.0                                     # scale relative to the reference size
    tube = (4 * s, 6 * s, w - 4 * s, h - 6 * s)
    # without a frame the mesh and the gas light fill the whole panel
    inner = ((12 * s, 20 * s, w - 12 * s, h - 20 * s) if prm["frame"]
             else (-8 * s, -8 * s, w + 8 * s, h + 8 * s))
    box = (21 * s, 42 * s, w - 21 * s, h - 42 * s)    # digit box (free space to the plates)

    img = np.zeros((h, w, 3), np.float32)

    if prm["frame"]:
        # glass body: very dark warm gradient, brighter rim
        body = rect_mask(size, tube, 12 * s)
        yy = np.linspace(0, 1, h, dtype=np.float32)[:, None, None]
        img += body[..., None] * (col((14, 6, 5)) + col((10, 3, 2)) * (1 - abs(yy - 0.5) * 2))
        rim = body - rect_mask(size, (tube[0] + 1.5 * s, tube[1] + 1.5 * s,
                                      tube[2] - 1.5 * s, tube[3] - 1.5 * s), 11 * s)
        img += np.clip(rim, 0, 1)[..., None] * col((55, 35, 32))

        # top / bottom mica plates
        for y0 in (tube[1] + 3 * s, tube[3] - 13 * s):
            plate = rect_mask(size, (inner[0] - 2 * s, y0, inner[2] + 2 * s, y0 + 10 * s), 2 * s)
            img = img * (1 - plate[..., None]) + plate[..., None] * col((38, 30, 30))

    def cathode_scale(k):
        return 1 + prm["jump"] * (0.5 - stack_depth(k))

    def cathode(k):
        """Shape of cathode k: bent wire, scaled by its depth in the stack."""
        bent = wobble(anchored_digit_strokes(k), prm["wobble"], seed=100 + k)
        return transform(bent, cathode_scale(k))

    if d is None:
        lit = np.zeros((h, w), np.float32)
    elif d == COLON:  # two glowing dots in front of the stack
        lit = stroke_mask(size, colon_strokes(), box, 3.0 * prm["wire"] * s)
    elif d in LETTERS:
        lit = stroke_mask(size, letter_strokes(d), letter_box(size), prm["wire"] * s)
    else:
        lit = stroke_mask(size, cathode(d), box, prm["wire"] * s)
    # the light of small signs is faint before norm(): 8-bit steps would show as edges
    spread = blur_float if d in SIGNS else blur
    glow_far = blur(lit, 9.0 * s)  # used for the lead wires below

    # Light field measured from a reference tube photo: 1 next to the wire, ~0.67 at 5 px,
    # ~0.48 at 10 px, ~0.32 at 16 px, ~0.18 at 25 px (135 px wide panel).
    def norm(a):
        m = float(a.max())
        return a / m if m > 0 else a

    field = np.clip(0.30 * norm(spread(lit, 2.0 * s)) + 0.45 * norm(spread(lit, 8.0 * s)) +
                    0.75 * norm(spread(lit, 24.0 * s)), 0, 1)
    interior = rect_mask(size, inner, 6 * s)
    yy2, xx2 = np.mgrid[0:h, 0:w].astype(np.float32)
    rr = np.hypot((xx2 - w / 2) / (w / 2), (yy2 - h / 2) / (h / 2))
    vig = np.clip(1 - prm["vignette"] * rr ** 2, 0.2, 1)
    field = np.maximum(field * vig, prm["gas_level"] * 0.1 * vig) * interior
    light = _ramp(field)  # colour of the gas light: orange-red near the wire -> red -> violet
    img = img * (1 - interior[..., None]) + light

    # anode mesh: its wires catch the light and read as lighter, pinkish lines
    mesh = hex_mesh(size, 4.2 * s, 0.7 * s, inner) * interior
    img += (mesh * (0.25 + 0.9 * field))[..., None] * (light * 0.55 + col(prm["mesh"]) *
                                                     (0.12 + 0.35 * field[..., None]))

    # unlit cathodes stacked behind: thin metal lines lit by the same field
    for k in range(10):
        if k == d:
            continue
        m = stroke_mask(size, cathode(k), box, 0.8 * s)
        if prm["depth"] > 0:
            m = blur(m, prm["depth"] * s)  # behind the lit cathode: slightly out of focus
        img += (m * (0.12 + 1.4 * field))[..., None] * col(prm["cathodes"]) * 0.8

    if prm["frame"]:
        # support rods between the mica plates, lit by the discharge
        rods = np.zeros((h, w), np.float32)
        for x in (inner[0] + 3 * s, inner[2] - 3 * s):
            rods = np.maximum(rods, rect_mask(size, (x - 0.8 * s, tube[1] + 12 * s, x + 0.8 * s,
                                                     tube[3] - 12 * s), 0.5 * s))
        img += (rods * (0.2 + 1.5 * field))[..., None] * col(prm["rods"])

    # the wire itself: a sharp yellow-white core (the reference has no soft orange halo)
    img = img * (1 - lit[..., None]) + lit[..., None] * col(prm["core"])

    # every cathode is held at its top and bottom centre: a short lead runs to the mica plate,
    # the violet cathode glow sits where wire and lead are welded
    if d is not None and d not in SIGNS:
        (top, bottom), = transform([[(0.5, 0.0), (0.5, 1.0)]], cathode_scale(d))
        attach = [(box[0] + u * (box[2] - box[0]), box[1] + v * (box[3] - box[1]))
                  for u, v in (top, bottom)]
        plates = (tube[1] + 13 * s, tube[3] - 13 * s) if prm["frame"] else (0.0, float(h))
        leads = np.zeros((h, w), np.float32)
        for (ax, ay), py in zip(attach, plates):
            leads = np.maximum(leads, stroke_mask(size, [[(0, 0), (0, 1)]], (ax, ay, ax, py),
                                                  0.8 * s))
        base = 0.4 if prm["frame"] else 0.12  # without plates the wire just fades out
        img += (leads * (base + 3.0 * glow_far))[..., None] * col(prm["lead_metal"])
        for (ax, ay), py in zip(attach, plates):
            ry = ay + (3.5 * s if py > ay else -3.5 * s)  # weld point just outside the digit
            ring = np.clip(dot_mask(size, ax, ry, 2.6 * s) - dot_mask(size, ax, ry, 1.2 * s), 0, 1)
            img = img * (1 - 0.6 * ring[..., None])  # metal ring in front of the glow
            img += blur(ring, 1.2 * s)[..., None] * col(prm["leads"]) * 1.8
            img += ring[..., None] * col((205, 180, 255)) * 0.9

    # glass highlights: a vertical streak on the left, a short one on the right shoulder
    if prm["frame"] and prm["reflection"] > 0:
        streak = blur(rect_mask(size, (tube[0] + 6 * s, tube[1] + 16 * s, tube[0] + 8.5 * s,
                                       tube[3] - 20 * s), 1.2 * s), 1.0 * s)
        streak += 0.6 * blur(rect_mask(size, (tube[2] - 9 * s, tube[1] + 14 * s, tube[2] - 7.5 * s,
                                              tube[1] + 60 * s), 0.8 * s), 0.8 * s)
        img += (streak * prm["reflection"])[..., None] * col((240, 235, 245))

    return to_image(np.clip(img, 0, 1))
