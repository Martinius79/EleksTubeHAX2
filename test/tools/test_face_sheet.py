# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests for the sheet cutter (tools/face_sheet.py).

Run: python -m unittest discover -s test/tools -v
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import face_sheet  # noqa: E402

NAMES = [n for names in face_sheet.ROWS for n in names]


def sheet(ground=(0, 0, 0), ink=(255, 60, 40), skip=(), shift=0) -> Image.Image:
    """Bars of different widths instead of digits; the colon is two dots."""
    im = Image.new("RGB", (1280, 720), ground)
    d = ImageDraw.Draw(im)
    for r, names in enumerate(face_sheet.ROWS):
        x, y = 60 + shift, 80 + 320 * r
        for name in names:
            width = {"1": 40, "colon": 30}.get(name, 110)
            if name == "colon":
                for dy in (60, 160):
                    d.ellipse((x, y + dy, x + 30, y + dy + 30), fill=ink)
            elif name not in skip:
                d.rectangle((x, y, x + width, y + 239), fill=ink)
            x += width + 80
    return im


def ink_box(im: Image.Image, ground) -> tuple[int, int, int, int]:
    on = np.abs(np.asarray(im).astype(int) - ground).sum(axis=2) > 150
    ys, xs = np.nonzero(on)
    return xs.min(), ys.min(), xs.max(), ys.max()


class Cut(unittest.TestCase):
    def check(self, im: Image.Image, ground) -> None:
        images = face_sheet.cut(im)
        self.assertEqual(sorted(images), sorted(NAMES + ["blank"]))
        for name in NAMES:
            self.assertEqual(images[name].size, (270, 480))
            x0, y0, x1, y1 = ink_box(images[name], ground)
            self.assertAlmostEqual((x0 + x1) / 2, 134.5, delta=3, msg=name)
            if name != "colon":
                self.assertAlmostEqual(y1 - y0, 0.8 * 480, delta=5, msg=name)
                self.assertAlmostEqual((y0 + y1) / 2, 239.5, delta=3, msg=name)
        self.assertEqual(images["blank"].getcolors(), [(270 * 480, tuple(ground))])

    def test_uneven_spacing(self):
        self.check(sheet(), (0, 0, 0))

    def test_light_background(self):
        self.check(sheet((240, 230, 200), (20, 20, 20), shift=30), (240, 230, 200))

    def test_no_rest_of_the_neighbours(self):
        narrow = face_sheet.cut(sheet())["1"]
        x0, _, x1, _ = ink_box(narrow, (0, 0, 0))
        self.assertLess(x1 - x0, 80)

    def test_background_brighter_at_one_side(self):
        im = np.asarray(sheet((60, 50, 90))).astype(int)
        slope = np.linspace(0, 10, im.shape[1])[None, :, None]
        images = face_sheet.cut(Image.fromarray(np.clip(im + slope, 0, 255).astype(np.uint8)))
        want = np.asarray(images["blank"]).astype(int)[0, 0]
        for name in NAMES:
            corner = np.asarray(images[name]).astype(int)[240, 20 if name in "1colon" else 2]
            self.assertLessEqual(np.abs(corner - want).max(), 2, name)

    def test_missing_digit(self):
        with self.assertRaisesRegex(face_sheet.SheetError, "row 0 to 5"):
            face_sheet.cut(sheet(skip=("3",)))

    def test_empty_picture(self):
        with self.assertRaisesRegex(face_sheet.SheetError, "no characters"):
            face_sheet.cut(Image.new("RGB", (1280, 720), (9, 9, 9)))


if __name__ == "__main__":
    unittest.main()
