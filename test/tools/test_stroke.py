# SPDX-License-Identifier: GPL-3.0-or-later
"""Thick strokes must be solid: no open wedges at the joints of curves (tools/facegen/common.py)."""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "facegen"))
import common  # noqa: E402
import neon  # noqa: E402

SIZE = (135, 240)
BOX = (22, 34, 113, 206)


def spine_distance(strokes) -> np.ndarray:
    """Distance of every pixel centre to the centre lines, in pixels."""
    yy, xx = np.mgrid[0:SIZE[1], 0:SIZE[0]] + 0.5
    dist = np.full((SIZE[1], SIZE[0]), 1e9)
    for st in strokes:
        pts = np.array([(BOX[0] + u * (BOX[2] - BOX[0]), BOX[1] + v * (BOX[3] - BOX[1]))
                        for u, v in st])
        for a, b in zip(pts[:-1], pts[1:]):
            ab = b - a
            t = ((xx - a[0]) * ab[0] + (yy - a[1]) * ab[1]) / max(ab @ ab, 1e-9)
            t = np.clip(t, 0, 1)
            dist = np.minimum(dist, np.hypot(xx - a[0] - t * ab[0], yy - a[1] - t * ab[1]))
    return dist


class Stroke(unittest.TestCase):
    def test_wide_strokes_are_solid_and_smooth(self):
        for d in range(10):
            skel = [neon.rounded_path(st, 0.08) for st in neon._RETRO[d]]
            skel = common.transform(skel, 1.0 - 0.03 * (d % 3), angle_deg=neon._TILT[d])
            skel = common.wobble(skel, 0.0024, seed=300 + d)
            dist = spine_distance(skel)
            for width in (5.0, 24.0):
                mask = common.stroke_mask(SIZE, skel, BOX, width)
                with self.subTest(digit=d, width=width):
                    self.assertGreater(mask[dist < width / 2 - 1.2].min(), 0.95)  # no holes
                    self.assertLess(mask[dist > width / 2 + 1.2].max(), 0.05)  # no spikes


if __name__ == "__main__":
    unittest.main()
