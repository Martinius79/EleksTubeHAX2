# SPDX-License-Identifier: GPL-3.0-or-later
"""Shared geometry and drawing helpers for the clock-face generators (tools/facegen).

Digit shapes are defined here once and used by every style, so all built-in faces share the
same original glyph geometry.
"""

from __future__ import annotations

import math

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

SS = 4  # supersampling factor

# --- digit geometry -------------------------------------------------------------------------
# Units: digit box u (0 = left, 1 = right), v (0 = top, 1 = bottom). Each digit is a list of
# strokes; each stroke is a list of (u, v) points. Angles in degrees, 0 = right, 90 = down.


def arc(cx, cy, rx, ry, a0, a1, n=64):
    return [(cx + rx * math.cos(math.radians(a0 + (a1 - a0) * i / n)),
             cy + ry * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]


R = 0.5  # horizontal radius of round parts


def digit_strokes(d: int) -> list[list[tuple[float, float]]]:
    if d == 0:
        top, bot = R * 0.95, 1 - R * 0.95
        return [arc(0.5, top, R, R * 0.95, 180, 360) + arc(0.5, bot, R, R * 0.95, 0, 180)
                + [(0.0, top)]]
    if d == 1:
        return [[(0.27, 0.16), (0.55, 0.0), (0.55, 1.0)], [(0.32, 1.0), (0.78, 1.0)]]
    if d == 2:
        return [arc(0.5, 0.25, R, 0.25, 180, 360 + 40) + [(0.0, 1.0), (1.0, 1.0)]]
    if d == 3:
        return [arc(0.5, 0.245, 0.43, 0.235, 200, 450) + [(0.34, 0.48)],
                arc(0.5, 0.74, R, 0.26, 270, 520)]
    if d == 4:
        return [[(0.74, 1.0), (0.74, 0.0), (0.0, 0.68), (1.0, 0.68)]]
    if d == 5:
        bowl = arc(0.5, 0.69, R, 0.31, 215, 520)
        return [[(0.92, 0.0), (0.12, 0.0)] + bowl]  # stem runs straight into the bowl
    if d == 6:
        return [arc(0.5, 0.69, R, 0.31, 0, 360), arc(1.1, 0.69, 1.1, 0.69, 180, 255)]
    if d == 7:
        return [[(0.0, 0.0), (1.0, 0.0), (0.3, 1.0)]]
    if d == 8:
        return [arc(0.5, 0.215, 0.41, 0.215, 90, 450), arc(0.5, 0.715, R, 0.285, -90, 270)]
    if d == 9:
        return [arc(0.5, 0.31, R, 0.31, 0, 360), arc(-0.1, 0.31, 1.1, 0.69, 0, 75)]
    raise ValueError(d)


def bezier(p0, p1, p2, p3, n: int = 32):
    """Cubic Bezier curve as n+1 points."""
    pts = []
    for k in range(n + 1):
        t = k / n
        a, b, c, e = (1 - t) ** 3, 3 * (1 - t) ** 2 * t, 3 * (1 - t) * t ** 2, t ** 3
        pts.append((a * p0[0] + b * p1[0] + c * p2[0] + e * p3[0],
                    a * p0[1] + b * p1[1] + c * p2[1] + e * p3[1]))
    return pts


def _swung_two(head_r: float = 0.47, head_h: float = 0.27):
    """A 2 with a round head, a swung (S-shaped) descent and a flat base."""
    head = arc(0.5, head_h, head_r, head_h, 195, 375)
    x0, y0 = head[-1]
    swing = bezier((x0, y0), (x0 - 0.02, y0 + 0.25), (0.22, 0.66), (0.03, 1.0))
    return [head + swing[1:] + [(0.97, 1.0)]]


def anchored_digit_strokes(d: int) -> list[list[tuple[float, float]]]:
    """Nixie digit shapes in the classic tube style: every digit passes the top centre (0.5, 0)
    and the bottom centre (0.5, 1), where real tubes hold the cathode on its support wires.
    Flattened 0 with straight sides, short 1, swung 2, angular 3, open 4 with a slightly
    slanted bar, 5 with a slanted stem, straight tails on 6 and 9."""
    if d == 0:
        return [arc(0.5, 0.30, 0.5, 0.30, 180, 360) + arc(0.5, 0.70, 0.5, 0.30, 0, 180)
                + [(0.0, 0.30)]]
    if d == 1:
        return [[(0.30, 0.13), (0.5, 0.0), (0.5, 1.0)], [(0.34, 1.0), (0.66, 1.0)]]
    if d == 2:
        return _swung_two()
    if d == 3:
        return [[(0.05, 0.0), (0.95, 0.0), (0.42, 0.40)] + arc(0.5, 0.69, 0.5, 0.31, 250, 515)]
    if d == 4:
        return [[(0.5, 0.0), (0.02, 0.66), (0.96, 0.62)], [(0.5, 0.30), (0.5, 1.0)]]
    if d == 5:
        return [[(0.86, 0.0), (0.24, 0.0), (0.12, 0.46)] + arc(0.5, 0.69, 0.5, 0.31, 222, 515)]
    if d == 6:
        return [arc(0.5, 0.69, 0.5, 0.31, 0, 360), [(0.04, 0.60), (0.5, 0.0)]]
    if d == 7:
        return [[(0.0, 0.0), (1.0, 0.0), (0.5, 1.0)]]
    if d == 9:
        return _rot180(anchored_digit_strokes(6))
    return digit_strokes(d)


def _rot180(strokes):
    return [[(1 - u, 1 - v) for u, v in st] for st in strokes]


def soviet_digit_strokes(d: int) -> list[list[tuple[float, float]]]:
    """Digit shapes in the manner of Soviet nixie tubes (IN-14 family): flat-topped 3, and the
    tube's family resemblance between shapes - the 2 mirrors the S-shaped 5 top-to-bottom, the 9
    is an upside-down 6, the 1 a single straight wire."""
    if d == 0:
        return [arc(0.5, 0.5, 0.5, 0.5, 0, 360)]
    if d == 1:
        return [[(0.5, 0.0), (0.5, 1.0)]]  # a single straight wire, no flag
    if d == 2:
        # the 5 flipped top-to-bottom: head arc, the same swung S, base bar
        return [[(u, 1 - v) for u, v in st] for st in soviet_digit_strokes(5)]
    if d == 3:
        return [[(0.04, 0.0), (0.96, 0.0), (0.42, 0.40)] + arc(0.5, 0.70, 0.5, 0.30, 252, 515)]
    if d == 4:
        return [[(0.76, 1.0), (0.76, 0.0), (0.0, 0.70), (1.0, 0.70)]]
    if d == 5:
        # one flowing S (after video stills of real IN-14 tubes): short top bar, a stem that
        # bends right from its left end, a soft diagonal into the bowl, bowl ending low left
        stroke = [(0.90, 0.0), (0.18, 0.0)]
        stroke += bezier((0.18, 0.0), (0.12, 0.13), (0.10, 0.27), (0.24, 0.36))[1:]
        stroke += bezier((0.24, 0.36), (0.42, 0.46), (0.72, 0.44), (0.88, 0.60))[1:]
        stroke += bezier((0.88, 0.60), (1.03, 0.76), (0.90, 1.0), (0.52, 1.0))[1:]
        stroke += bezier((0.52, 1.0), (0.30, 1.0), (0.12, 0.95), (0.05, 0.85))[1:]
        return [stroke]
    if d == 6:
        return [arc(0.5, 0.70, 0.48, 0.30, 0, 360), [(0.08, 0.62), (0.70, 0.0)]]
    if d == 7:
        return [[(0.0, 0.0), (1.0, 0.0), (0.28, 1.0)]]
    if d == 8:
        return [arc(0.5, 0.22, 0.40, 0.22, 90, 450), arc(0.5, 0.72, 0.48, 0.28, -90, 270)]
    if d == 9:
        return _rot180(soviet_digit_strokes(6))
    raise ValueError(d)


COLON = ":"  # the sign between hours and minutes, in place of a digit
COLON_V = (0.32, 0.68)  # height of its dots in the digit box
AM, PM = "am", "pm"  # on the spare tube of the four-digit clock in 12-hour format
LETTERS = (AM, PM)
SIGNS = (COLON, *LETTERS)


def colon_strokes() -> list[list[tuple[float, float]]]:
    """The colon as two strokes without length: stroke_mask() draws them as round dots."""
    return [[(0.5, v), (0.5, v)] for v in COLON_V]


_LETTER = {
    "a": [[(0.0, 1.0), (0.5, 0.0), (1.0, 1.0)], [(0.19, 0.64), (0.81, 0.64)]],
    "p": [[(0.0, 1.0), (0.0, 0.0), (0.55, 0.0)] + arc(0.55, 0.28, 0.45, 0.28, 270, 450)
          + [(0.0, 0.56)]],
    "m": [[(0.0, 1.0), (0.0, 0.0), (0.5, 0.62), (1.0, 0.0), (1.0, 1.0)]],
}


def letter_strokes(sign: str) -> list[list[tuple[float, float]]]:
    """AM or PM as strokes in the unit square, to be drawn in letter_box()."""
    width = 0.41  # of one letter, the rest is the space between them
    return [[(i * (1 - width) + u * width, v) for u, v in st]
            for i, letter in enumerate(sign) for st in _LETTER[letter]]


def letter_box(size) -> tuple[float, float, float, float]:
    """Pixel box of AM / PM: the middle of the panel."""
    w, h = size
    return 0.18 * w, h / 2 - 0.19 * w, 0.82 * w, h / 2 + 0.19 * w


def colon_squares(box, side: float, skew: float = 0.0):
    """The colon of segment displays: two squares (pixel coordinates), slanted like the digits."""
    x0, y0, x1, y1 = box
    cx, cy, h = (x0 + x1) / 2, (y0 + y1) / 2, side / 2
    out = []
    for v in COLON_V:
        y = y0 + v * (y1 - y0)
        out.append([(cx + dx + skew * (cy - y - dy), y + dy)
                    for dx, dy in ((-h, -h), (h, -h), (h, h), (-h, h))])
    return out


# --- rendering ------------------------------------------------------------------------------


def to_px(pts, box):
    x0, y0, x1, y1 = box
    return [((x0 + u * (x1 - x0)) * SS, (y0 + v * (y1 - y0)) * SS) for u, v in pts]


def downsample(im, size):
    return np.asarray(im.resize(size, Image.LANCZOS), dtype=np.float32) / 255.0


def stroke_mask(size, strokes, box, width):
    """Anti-aliased stroke mask as float array in [0, 1] at final resolution."""
    w, h = size
    im = Image.new("L", (w * SS, h * SS), 0)
    dr = ImageDraw.Draw(im)
    lw = max(1, round(width * SS))
    for s in strokes:
        pts = to_px(s, box)
        dr.line(pts, fill=255, width=lw)
        # Round joins drawn here: Pillow's joint="curve" leaves thin wedges open between the short
        # segments of a curve (visible as holes in outlines built from two masks).
        r = lw / 2
        for x, y in pts:
            dr.ellipse((x - r, y - r, x + r, y + r), fill=255)
    return downsample(im, size)


def dot_mask(size, x, y, r):
    w, h = size
    im = Image.new("L", (w * SS, h * SS), 0)
    ImageDraw.Draw(im).ellipse(((x - r) * SS, (y - r) * SS, (x + r) * SS, (y + r) * SS), fill=255)
    return downsample(im, size)


def blur(a, radius):
    im = Image.fromarray(np.clip(a * 255, 0, 255).astype(np.uint8))
    return np.asarray(im.filter(ImageFilter.GaussianBlur(radius)), dtype=np.float32) / 255.0


def blur_float(a, sigma):
    """Gaussian blur without the 8-bit steps of blur() - for wide, faint glows."""
    r = max(1, int(np.ceil(sigma * 4)))
    k = np.exp(-0.5 * (np.arange(-r, r + 1) / sigma) ** 2)
    k = (k / k.sum()).astype(np.float32)
    out = np.asarray(a, dtype=np.float32)
    for axis in (0, 1):
        pad = [(r, r) if i == axis else (0, 0) for i in (0, 1)]
        out = np.apply_along_axis(np.convolve, axis, np.pad(out, pad, mode="edge"), k, "valid")
    return out.astype(np.float32)


def _bayer(n: int) -> np.ndarray:
    m = np.zeros((1, 1))
    while m.shape[0] < n:
        m = np.block([[4 * m, 4 * m + 2], [4 * m + 3, 4 * m + 1]])
    return (m + 0.5) / m.size


def dither565(im: Image.Image) -> Image.Image:
    """Ordered dithering to the colours of RGB565 (still an 8-bit image). Dark gradients turn into
    fine dot patterns instead of visible bands; 0 and 255 stay exact."""
    a = np.asarray(im.convert("RGB"), dtype=np.float64) / 255.0
    h, w = a.shape[:2]
    t = np.tile(_bayer(8), (h // 8 + 1, w // 8 + 1))[:h, :w]
    out = np.empty(a.shape, np.uint8)
    for c, levels in enumerate((31, 63, 31)):
        # epsilon: a value that is exactly a level must not be rounded down
        q = np.minimum(np.floor(a[..., c] * levels + t + 1e-9), levels).astype(np.uint32)
        out[..., c] = (q << 3) | (q >> 2) if levels == 31 else (q << 2) | (q >> 4)
    return Image.fromarray(out, "RGB")


def rect_mask(size, rect, radius):
    w, h = size
    im = Image.new("L", (w * SS, h * SS), 0)
    x0, y0, x1, y1 = rect
    ImageDraw.Draw(im).rounded_rectangle((x0 * SS, y0 * SS, x1 * SS, y1 * SS),
                                         radius=radius * SS, fill=255)
    return downsample(im, size)


def col(rgb):
    return np.array(rgb, dtype=np.float32)[None, None, :] / 255.0


def to_image(img: np.ndarray) -> Image.Image:
    """Float RGB array in [0, 1] -> 8-bit PIL image."""
    return Image.fromarray(np.clip(img * 255 + 0.5, 0, 255).astype(np.uint8), "RGB")


def polygon_mask(size, polygons) -> np.ndarray:
    """Anti-aliased mask of filled polygons given in final pixel coordinates."""
    w, h = size
    im = Image.new("L", (w * SS, h * SS), 0)
    dr = ImageDraw.Draw(im)
    for pts in polygons:
        dr.polygon([(x * SS, y * SS) for x, y in pts], fill=255)
    return downsample(im, size)


def parse_color(value) -> tuple[int, int, int]:
    """'#rrggbb', 'rrggbb' or an (r, g, b) tuple -> (r, g, b)."""
    if isinstance(value, (tuple, list)):
        r, g, b = (int(c) for c in value)
    else:
        v = str(value).lstrip("#")
        if len(v) != 6:
            raise ValueError(f"colour must be #rrggbb, got {value!r}")
        r, g, b = (int(v[i:i + 2], 16) for i in (0, 2, 4))
    return r, g, b


def glow(mask: np.ndarray, s: float, color, strength: float = 1.0,
         core=(255, 240, 220)) -> np.ndarray:
    """Light emitted by a lit mask: white-hot core, coloured near and far glow (linear RGB)."""
    near = blur(mask, 1.8 * s)
    far = blur(mask, 7.0 * s)
    wide = blur(mask, 22.0 * s)
    c = col(color)
    img = wide[..., None] * c * 0.9 * strength
    img = img + far[..., None] * c * 1.5 * strength
    img = img + near[..., None] * c * 2.0
    img = img + mask[..., None] * (c * 0.6 + col(core) * 0.9)
    return img


def tonemap(img: np.ndarray, exposure: float = 1.4) -> np.ndarray:
    """Soft saturation instead of hard clipping for additive light."""
    return 1 - np.exp(-img * exposure)


# --- hand-made look --------------------------------------------------------------------------

# Cathode stack order of IN-14 style tubes, front to back.
NIXIE_STACK = (1, 6, 2, 7, 5, 0, 4, 9, 8, 3)


def stack_depth(d: int) -> float:
    """Position of digit d in the cathode stack: 0.0 = front, 1.0 = back."""
    return NIXIE_STACK.index(d) / (len(NIXIE_STACK) - 1)


def wobble(strokes, amount: float, seed: int):
    """Bend strokes slightly like hand-formed wire: smooth, deterministic displacement along the
    path (amount in unit-box coordinates, e.g. 0.006)."""
    if amount <= 0:
        return strokes
    rng = np.random.default_rng(seed)
    out = []
    for st in strokes:
        pts = np.asarray(st, dtype=np.float64)
        seg = np.r_[0.0, np.cumsum(np.hypot(*np.diff(pts, axis=0).T))]
        t = seg / seg[-1] if seg[-1] > 0 else seg
        disp = np.zeros_like(pts)
        for axis in (0, 1):
            for freq in (1.3, 2.9, 5.1):
                phase = rng.uniform(0, 2 * np.pi)
                disp[:, axis] += np.sin(2 * np.pi * freq * t + phase) / freq
        closed = np.allclose(pts[0], pts[-1])
        if closed:  # keep loops closed
            disp -= np.outer(t, disp[-1] - disp[0]) + disp[0]
        out.append([tuple(p) for p in pts + disp * amount])
    return out


def transform(strokes, scale: float = 1.0, dx: float = 0.0, dy: float = 0.0,
              angle_deg: float = 0.0):
    """Scale/rotate strokes around the unit-box centre, then shift (unit coordinates)."""
    a = math.radians(angle_deg)
    ca, sa = math.cos(a), math.sin(a)
    out = []
    for st in strokes:
        pts = []
        for u, v in st:
            x, y = (u - 0.5) * scale, (v - 0.5) * scale
            pts.append((0.5 + x * ca - y * sa + dx, 0.5 + x * sa + y * ca + dy))
        out.append(pts)
    return out


def rounded_path(points, radius: float, n: int = 6):
    """Polyline with rounded inner corners (radius in unit coordinates)."""
    pts = [np.asarray(p, dtype=np.float64) for p in points]
    if len(pts) < 3 or radius <= 0:
        return [tuple(p) for p in pts]
    out = [tuple(pts[0])]
    for i in range(1, len(pts) - 1):
        a, b, c = pts[i - 1], pts[i], pts[i + 1]
        u1, u2 = (a - b), (c - b)
        l1, l2 = np.linalg.norm(u1), np.linalg.norm(u2)
        if l1 == 0 or l2 == 0:
            continue
        r = min(radius, l1 / 2, l2 / 2)
        p1, p2 = b + u1 / l1 * r, b + u2 / l2 * r
        for k in range(n + 1):  # quadratic Bezier from p1 via b to p2
            t = k / n
            q = (1 - t) ** 2 * p1 + 2 * (1 - t) * t * b + t ** 2 * p2
            out.append(tuple(q))
    out.append(tuple(pts[-1]))
    return out
