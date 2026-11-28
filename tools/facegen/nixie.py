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

from common import (SS, anchored_digit_strokes, blur, col, dot_mask, downsample, parse_color, rect_mask,
                    stack_depth, stroke_mask, to_image, transform, wobble)

NAME = "nixie"
PARAMS = {
    "gas": (150, 9, 2),  # neon gas fill of the tube
    "mesh": (225, 52, 36),  # anode mesh lit by the discharge
    "cathodes": (150, 70, 105),  # unlit cathodes behind the lit one
    "ambient": (180, 12, 0),  # wide glow
    "far": (250, 35, 5),  # mid glow
    "near": (255, 85, 15),  # glow close to the wire
    "core": (255, 228, 182),  # the wire itself (hot)
    "leads": (170, 120, 255),  # violet glow points at the cathode lead-ins
    "rods": (120, 96, 88),  # support rods
    "reflection": 0.22,  # highlights on the glass
    "depth": 0.6,  # blur of the cathodes behind the lit one (px at 135 wide)
    "wobble": 0.007,  # hand-bent wire irregularity (unit box)
    "jump": 0.05,  # size difference front/back of the cathode stack
    "lead_metal": (150, 120, 110),  # lead wires from the support points to the cathode
    "wire": 3.3,  # lit cathode wire width at 135 px panel width
    "gas_level": 0.40,  # base brightness of the gas fill and mesh
    "vignette": 0.45,  # darker towards the tube walls
    "exposure": 1.55,  # overall brightness / contrast
}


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


def render(d: int | None, size=(135, 240), **params) -> Image.Image:
    """Digit d lit, or d=None for a blank (unlit) tube."""
    prm = {k: parse_color(v) if isinstance(PARAMS[k], tuple) else v
           for k, v in {**PARAMS, **params}.items()}
    w, h = size
    s = w / 135.0                                     # scale relative to the reference size
    tube = (4 * s, 6 * s, w - 4 * s, h - 6 * s)
    inner = (12 * s, 20 * s, w - 12 * s, h - 20 * s)
    box = (21 * s, 42 * s, w - 21 * s, h - 42 * s)    # digit box (free space to the plates)

    img = np.zeros((h, w, 3), np.float32)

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

    lit = (stroke_mask(size, cathode(d), box, prm["wire"] * s) if d is not None
           else np.zeros((h, w), np.float32))
    glow_near = blur(lit, 1.6 * s)
    glow_far = blur(lit, 9.0 * s)
    ambient = blur(lit, 28.0 * s)
    flood = blur(lit, 60.0 * s)

    # neon gas fill: the whole tube interior is washed in red light
    interior = rect_mask(size, inner, 6 * s)
    # vignette: the gas light falls off towards the tube walls
    yy2, xx2 = np.mgrid[0:h, 0:w].astype(np.float32)
    rr = np.hypot((xx2 - w / 2) / (w / 2), (yy2 - h / 2) / (h / 2))
    vig = np.clip(1 - prm["vignette"] * rr ** 2, 0.2, 1)
    img += (interior * vig * (prm["gas_level"] + 9.0 * flood))[..., None] * col(prm["gas"])

    # anode mesh, lit by the digit
    mesh = hex_mesh(size, 4.2 * s, 0.7 * s, inner)
    mesh_light = 0.35 + 8.0 * flood + 3.0 * ambient + 3.0 * glow_far
    img += (mesh * vig * np.clip(mesh_light, 0, 2.2))[..., None] * col(prm["mesh"])

    # unlit cathodes stacked behind, slightly offset, dim and lit by the active digit
    for k in range(10):
        if k == d:
            continue
        m = stroke_mask(size, cathode(k), box, 0.8 * s)
        if prm["depth"] > 0:
            m = blur(m, prm["depth"] * s)  # behind the lit cathode: slightly out of focus
        img += (m * (0.28 + 6.0 * flood + 2.5 * ambient))[..., None] * col(prm["cathodes"])

    # support rods between the mica plates, lit by the discharge
    rods = np.zeros((h, w), np.float32)
    for x in (inner[0] + 3 * s, inner[2] - 3 * s):
        rods = np.maximum(rods, rect_mask(size, (x - 0.8 * s, tube[1] + 12 * s, x + 0.8 * s,
                                                 tube[3] - 12 * s), 0.5 * s))
    img += (rods * (0.25 + 5.0 * flood + 1.5 * ambient))[..., None] * col(prm["rods"])

    # warm orange discharge glow around the lit wire
    img += ambient[..., None] * col(prm["ambient"]) * 1.0
    img += glow_far[..., None] * col(prm["far"]) * 2.4
    img += glow_near[..., None] * col(prm["near"]) * 2.7
    img += lit[..., None] * col(prm["core"]) * 2.7

    # every cathode is held at its top and bottom centre: a short lead runs to the mica plate,
    # the violet cathode glow sits where wire and lead are welded
    if d is not None:
        (top, bottom), = transform([[(0.5, 0.0), (0.5, 1.0)]], cathode_scale(d))
        attach = [(box[0] + u * (box[2] - box[0]), box[1] + v * (box[3] - box[1]))
                  for u, v in (top, bottom)]
        plates = (tube[1] + 13 * s, tube[3] - 13 * s)
        leads = np.zeros((h, w), np.float32)
        for (ax, ay), py in zip(attach, plates):
            leads = np.maximum(leads, stroke_mask(size, [[(0, 0), (0, 1)]], (ax, ay, ax, py),
                                                  0.8 * s))
        img += (leads * (0.4 + 3.0 * glow_far))[..., None] * col(prm["lead_metal"])
        for (ax, ay), py in zip(attach, plates):
            ry = ay + (3.5 * s if py > ay else -3.5 * s)  # weld point just outside the digit
            ring = np.clip(dot_mask(size, ax, ry, 2.6 * s) - dot_mask(size, ax, ry, 1.2 * s), 0, 1)
            img = img * (1 - 0.6 * ring[..., None])  # metal ring in front of the glow
            img += blur(ring, 1.2 * s)[..., None] * col(prm["leads"]) * 1.8
            img += ring[..., None] * col((205, 180, 255)) * 0.9

    # glass highlights: a vertical streak on the left, a short one on the right shoulder
    if prm["reflection"] > 0:
        streak = blur(rect_mask(size, (tube[0] + 6 * s, tube[1] + 16 * s, tube[0] + 8.5 * s,
                                       tube[3] - 20 * s), 1.2 * s), 1.0 * s)
        streak += 0.6 * blur(rect_mask(size, (tube[2] - 9 * s, tube[1] + 14 * s, tube[2] - 7.5 * s,
                                              tube[1] + 60 * s), 0.8 * s), 0.8 * s)
        img += (streak * prm["reflection"])[..., None] * col((240, 235, 245))

    img = 1 - np.exp(-img * prm["exposure"])  # soft tone mapping, no hard clipping
    return to_image(img)
