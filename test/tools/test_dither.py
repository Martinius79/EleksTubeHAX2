# SPDX-License-Identifier: GPL-3.0-or-later
"""Dithering to RGB565 (tools/facegen/common.py)."""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "facegen"))
sys.path.insert(0, str(ROOT / "tools" / "etf"))
import common  # noqa: E402
import etf  # noqa: E402


def flat(value: int) -> Image.Image:
    return Image.new("RGB", (64, 64), (value, value, value))


class Dither(unittest.TestCase):
    def test_black_and_white_stay_exact(self):
        for v in (0, 255):
            self.assertEqual(np.unique(np.asarray(common.dither565(flat(v)))).tolist(), [v])

    def test_mean_brightness_is_kept(self):
        for v in range(1, 255, 7):
            a = np.asarray(common.dither565(flat(v)), dtype=float)
            for c in range(3):
                self.assertLess(abs(a[..., c].mean() - v), 1.0, (v, c))

    def test_result_is_exact_in_rgb565(self):
        rng = np.random.default_rng(1)
        im = Image.fromarray(rng.integers(0, 256, (48, 40, 3), dtype=np.uint8), "RGB")
        d = np.asarray(common.dither565(im))
        np.testing.assert_array_equal(etf.rgb565_to_rgb(etf.rgb_to_565(d)), d)

    def test_dark_gradient_has_no_band_edges(self):
        ramp = np.repeat(np.linspace(0, 24, 256)[None, :], 64, axis=0)
        im = Image.fromarray(np.repeat(ramp[..., None], 3, axis=2).astype(np.uint8), "RGB")
        a = np.asarray(common.dither565(im), dtype=float)[..., 0]
        columns = a.reshape(64, 32, 8).mean(axis=(0, 2))  # 8-pixel averages, full dither cells
        self.assertLess(np.abs(np.diff(columns)).max(), 2.0)  # a plain 565 step is about 8


if __name__ == "__main__":
    unittest.main()
