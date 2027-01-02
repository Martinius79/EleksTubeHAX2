# SPDX-License-Identifier: GPL-3.0-or-later
"""Cut a sheet with all digits in one picture into the images of a clock face (docs/FACE_PROMPTS.md).

    python tools/face_sheet.py sheet.png out/my-face [--size 270x480]

The sheet has two rows on an even background: 0 1 2 3 4 5 and 6 7 8 9 : with an empty place at the
end. The characters need not sit in an exact grid, they are found by the gaps between them. Writes
0.png .. 9.png, colon.png, blank.png and preview.png with all of them side by side.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROWS = (("0", "1", "2", "3", "4", "5"), ("6", "7", "8", "9", "colon"))
CONTRAST = 0.35  # share of the strongest contrast that belongs to a character, not to its glow
NEAR = 45  # background pixels differ from the average background by less (sum over R, G, B)
FILL_H = 0.80  # height of the digits in the image
FILL_W = 0.86  # greatest width of a digit in the image


class SheetError(Exception):
    pass


def spans(on: np.ndarray) -> list[tuple[int, int]]:
    """Runs of True as (start, end)."""
    edges = np.flatnonzero(np.diff(np.concatenate(([0], on.astype(np.int8), [0]))))
    return [(int(a), int(b)) for a, b in edges.reshape(-1, 2)]


def join(parts: list[tuple[int, int]], count: int, what: str) -> list[tuple[int, int]]:
    """Join the parts with the smallest gaps between them until `count` are left."""
    parts = list(parts)
    if len(parts) < count:
        raise SheetError(f"{what}: {len(parts)} characters found, expected {count} - do they touch, "
                         "or is one missing?")
    while len(parts) > count:
        i = min(range(len(parts) - 1), key=lambda k: parts[k + 1][0] - parts[k][1])
        parts[i:i + 2] = [(parts[i][0], parts[i + 1][1])]
    return parts


def find(rgb: np.ndarray) -> tuple[np.ndarray, dict[str, tuple[int, int, int, int]]]:
    """Background colour and the box (x0, y0, x1, y1) of every character."""
    h, w, _ = rgb.shape
    edge = max(2, h // 60)
    border = np.concatenate([rgb[:edge].reshape(-1, 3), rgb[-edge:].reshape(-1, 3),
                             rgb[:, :edge].reshape(-1, 3), rgb[:, -edge:].reshape(-1, 3)])
    ground = np.median(border, axis=0)
    contrast = np.abs(rgb.astype(np.float32) - ground).sum(axis=2)
    top = float(np.percentile(contrast, 99))
    if top < 60:
        raise SheetError("no characters found: too little contrast to the background")
    on = contrast > CONTRAST * top
    stray = max(1, w // 600)  # pixels in a line that are noise
    rows = [s for s in spans(on.sum(axis=1) > stray) if s[1] - s[0] > h // 60]
    rows = join(rows, 2, "rows")
    boxes: dict[str, tuple[int, int, int, int]] = {}
    for names, (y0, y1) in zip(ROWS, rows):
        cols = [s for s in spans(on[y0:y1].sum(axis=0) > stray) if s[1] - s[0] > w // 300]
        for name, (x0, x1) in zip(names, join(cols, len(names), f"row {names[0]} to {names[-1]}")):
            boxes[name] = (x0, y0, x1, y1)
    widths = sorted(b[2] - b[0] for n, b in boxes.items() if n != "colon")
    if widths[-1] > 2.2 * widths[len(widths) // 2]:
        raise SheetError("one character is far wider than the others - do two of them touch?")
    return ground, boxes


def level(part: Image.Image, ground: np.ndarray) -> Image.Image:
    """Shift the colour so that the background here is the same as in the whole sheet."""
    rgb = np.asarray(part).astype(np.float32)
    near = np.abs(rgb - ground).sum(axis=2) < NEAR
    if near.mean() < 0.1:
        return part
    shift = ground - np.median(rgb[near], axis=0)
    return Image.fromarray(np.clip(np.rint(rgb + shift), 0, 255).astype(np.uint8))


def cut(sheet: Image.Image, size: tuple[int, int] = (270, 480)) -> dict[str, Image.Image]:
    """The images of a face by name, all in the same scale."""
    rgb = np.asarray(sheet.convert("RGB"))
    h, w, _ = rgb.shape
    ground, boxes = find(rgb)
    digits = [b for n, b in boxes.items() if n != "colon"]
    ch = max(max(b[3] - b[1] for b in digits) / FILL_H,
             max(b[2] - b[0] for b in digits) / FILL_W * size[1] / size[0])
    cw = ch * size[0] / size[1]
    row_mid = (boxes["0"][3] + boxes["6"][1]) / 2
    even = Image.new("RGB", size, tuple(int(round(v)) for v in ground))
    images = {"blank": even}
    for names in ROWS:
        for i, name in enumerate(names):
            x0, y0, x1, y1 = boxes[name]
            # the part of the sheet that belongs to this character: half way to its neighbours
            left = (boxes[names[i - 1]][2] + x0) / 2 if i else 0
            right = (boxes[names[i + 1]][0] + x1) / 2 if i + 1 < len(names) else w
            if name == "colon":
                right = min(w, x1 + (x0 - left))  # the empty place may hold something
            upper, lower = (0, row_mid) if names is ROWS[0] else (row_mid, h)
            cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
            box = (cx - cw / 2, cy - ch / 2, cx + cw / 2, cy + ch / 2)
            part = sheet.convert("RGB").transform(size, Image.Transform.EXTENT, box,
                                                  Image.Resampling.BICUBIC)
            part = level(part, ground)
            # fade into the background at the border of the part, so a glow ends without an edge
            sx = box[0] + (np.arange(size[0]) + 0.5) * cw / size[0]
            sy = box[1] + (np.arange(size[1]) + 0.5) * ch / size[1]
            soft = max(1.0, 0.04 * cw)
            mx = np.clip(np.minimum(sx - left, right - sx) / soft, 0, 1)
            my = np.clip(np.minimum(sy - upper, lower - sy) / soft, 0, 1)
            mask = Image.fromarray((np.outer(my, mx) * 255).astype(np.uint8))
            images[name] = Image.composite(part, even, mask)
    return images


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    ap.add_argument("sheet", type=Path)
    ap.add_argument("out", type=Path, help="directory for the images")
    ap.add_argument("--size", default="270x480", help="size of the images (default %(default)s)")
    args = ap.parse_args()
    size = tuple(int(v) for v in args.size.lower().split("x"))
    if len(size) != 2 or min(size) < 16:
        ap.error("--size: expected WIDTHxHEIGHT")
    try:
        with Image.open(args.sheet) as im:
            images = cut(im, size)
    except (SheetError, OSError) as err:
        print(f"{args.sheet}: {err}", file=sys.stderr)
        return 1
    args.out.mkdir(parents=True, exist_ok=True)
    order = [n for names in ROWS for n in names] + ["blank"]
    preview = Image.new("RGB", ((size[0] + 4) * len(order), size[1]), (128, 128, 128))
    for i, name in enumerate(order):
        images[name].save(args.out / f"{name}.png")
        preview.paste(images[name], (i * (size[0] + 4), 0))
    preview.save(args.out / "preview.png")
    print(f"{len(order)} images in {args.out}, check preview.png")
    return 0


if __name__ == "__main__":
    sys.exit(main())
