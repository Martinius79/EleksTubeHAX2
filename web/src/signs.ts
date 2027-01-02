// SPDX-License-Identifier: GPL-3.0-or-later
// Signs an image set has no picture for, made from its digits (P8.3): the colon and AM / PM of the
// four-digit clock and the blank tube behind them. The look is measured, not guessed: how the colour
// changes from the middle of a stroke over its edge into the glow. The signs get the same course.

import { type Image565, rgb565ToRgba, rgbaTo565 } from './etf.ts';

export const CODE_BLANK = 0x20;
export const CODE_COLON = 0x3a;
export const CODE_AM = 0xe000;
export const CODE_PM = 0xe001;

const DOTS_V = [0.32, 0.68]; // height of the dots in the digit box, as in tools/facegen
const CORE = 0.6; // pixels with this share of the strongest contrast belong to a stroke
const SHARP = 0.35; // digits without a glow have more contrast than this right behind their edge
const DIM = 0.2; // as CORE, for digits without a glow: dark parts belong to a stroke as well
const SAME = 24; // colours closer than this (sum over R, G, B) are the same
const ROUNDS = 200; // steps towards the calculated blank tube, enough for 240 lines
const PLAIN = 0.8; // share of the frame around the digits in one colour that makes a plain background
const NIGHT = 100; // brightness (sum over R, G, B) of the frame of a dark tube
const HAZE = 0.5; // share of the tube where the digits must differ to take its soft light for their glow
const STRUCTURE = 0.08; // share of the blank tube that makes it more than a plain background (rests: up to 0.075)
const COLOURFUL = 50; // median distance from the mean hue (sum over R, G, B) that makes digits multicoloured
const INK = 0.45; // share of the strongest contrast in the parts of multicoloured digits that signs are cut from
const MESH = 1.25; // strokes grow by more than this when the gaps of a mesh in front of them are closed
const FLAT = 0.9; // share of the blank tube in one colour that makes it a plain background

type Rgb = [number, number, number];
type Line = [number, number, number, number]; // x0, y0, x1, y1

/** Letters in the unit square, as in tools/facegen/common.py. */
const LETTERS: Record<string, [number, number][][]> = {
  A: [
    [[0, 1], [0.5, 0], [1, 1]],
    [[0.19, 0.64], [0.81, 0.64]],
  ],
  P: [[[0, 1], [0, 0], [0.55, 0], ...arc(0.55, 0.28, 0.45, 0.28), [0, 0.56]]],
  M: [[[0, 1], [0, 0], [0.5, 0.62], [1, 0], [1, 1]]],
};

/** The same for digits made of dots, 5 x 7. */
const DOT_LETTERS: Record<string, string[]> = {
  A: ['.###.', '#...#', '#...#', '#####', '#...#', '#...#', '#...#'],
  P: ['####.', '#...#', '#...#', '####.', '#....', '#....', '#....'],
  M: ['#...#', '##.##', '#.#.#', '#.#.#', '#...#', '#...#', '#...#'],
};

/** Right half of an ellipse, from the top to the bottom. */
function arc(cx: number, cy: number, rx: number, ry: number): [number, number][] {
  return Array.from({ length: 13 }, (_, i) => {
    const a = (Math.PI * i) / 12 - Math.PI / 2;
    return [cx + rx * Math.cos(a), cy + ry * Math.sin(a)];
  });
}

/** Lines of each of two letters in a box around (cx, cy), 0.64 x 0.38 panel widths. */
function letterLines(text: string, cx: number, cy: number, w: number): Line[][] {
  const width = 0.41; // of one letter, the rest is the space between them
  const at = (i: number, [u, v]: [number, number]) => [cx + (i * (1 - width) + u * width - 0.5) * 0.64 * w, cy + (v - 0.5) * 0.38 * w];
  return [...text].map((c, i) => LETTERS[c].flatMap((s) => s.slice(1).map((p, k) => [...at(i, s[k]), ...at(i, p)] as Line)));
}

function lineDistance([x0, y0, x1, y1]: Line, x: number, y: number): number {
  const [dx, dy] = [x1 - x0, y1 - y0];
  const len2 = dx * dx + dy * dy;
  const f = len2 ? Math.min(1, Math.max(0, ((x - x0) * dx + (y - y0) * dy) / len2)) : 0;
  return Math.hypot(x - x0 - f * dx, y - y0 - f * dy);
}

/** Squared distance of every pixel to the nearest pixel with `on` (Felzenszwalb & Huttenlocher). */
function distance2(on: Uint8Array, w: number, h: number): Float64Array {
  const FAR = 1e9;
  const d = Float64Array.from(on, (v) => (v ? 0 : FAR));
  const pass = (n: number, start: number, step: number) => {
    const f = new Float64Array(n);
    for (let i = 0; i < n; i++) f[i] = d[start + i * step];
    const v = new Int32Array(n);
    const z = new Float64Array(n + 1);
    let k = 0;
    z[0] = -Infinity;
    z[1] = Infinity;
    for (let q = 1; q < n; q++) {
      let s = (f[q] + q * q - f[v[k]] - v[k] * v[k]) / (2 * q - 2 * v[k]);
      while (s <= z[k]) {
        k--;
        s = (f[q] + q * q - f[v[k]] - v[k] * v[k]) / (2 * q - 2 * v[k]);
      }
      v[++k] = q;
      z[k] = s;
      z[k + 1] = Infinity;
    }
    k = 0;
    for (let q = 0; q < n; q++) {
      while (z[k + 1] < q) k++;
      d[start + q * step] = (q - v[k]) ** 2 + f[v[k]];
    }
  };
  for (let x = 0; x < w; x++) pass(h, x, w);
  for (let y = 0; y < h; y++) pass(w, y * w, 1);
  return d;
}

/** The strongest contrast in a histogram of `count` pixels, ignoring a few stray ones. */
function strongest(hist: Uint32Array, count: number): number {
  let top = 765;
  for (let seen = 0; top > 0; top--) {
    seen += hist[top];
    if (seen > count / 200) break;
  }
  return top;
}

/** With `weighted` every value counts as often as it is large. */
function median(v: number[], weighted = false): number {
  v.sort((a, b) => a - b);
  if (!weighted) return v[v.length >> 1];
  let rest = v.reduce((t, x) => t + x, 0) / 2;
  return v.find((x) => (rest -= x) <= 0) ?? v[v.length - 1];
}

/**
 * The unlit tube, estimated from the digits: per pixel the darkest digit (the lightest one on faces
 * with dark digits), or the one closest to a background in one colour, which also drops shadows. Then
 * the rests are removed where every digit gives light. A picture of the blank tube in the set is
 * better.
 */
export function makeBlank(digits: Image565[]): Image565 {
  const { w, h } = digits[0];
  const rgba = digits.map((d) => rgb565ToRgba(d.px));
  let ground = plainGround(rgba, w, h);
  let px = extreme(digits, rgba, ground);
  const structure = !!ground && hasStructure(px, rgba, ground);
  if (structure) {
    ground = undefined;
    px = extreme(digits, rgba);
  }
  replaceRests(px, digits, rgba, structure, ground);
  // thin wires under the haze would be taken for rests
  if (ground || structure || !removeHaze(px, rgba, w, h)) clearRests(px, digits);
  return { w, h, px };
}

/** Smallest (sign 1) or largest (-1) value within `r` pixels in x and y. */
function extremeAround(v: ArrayLike<number>, w: number, h: number, r: number, sign: number): Float32Array {
  const pass = (from: ArrayLike<number>, count: number, step: number, lines: number, next: number) => {
    const to = new Float32Array(w * h);
    for (let l = 0; l < lines; l++) {
      for (let i = 0; i < count; i++) {
        let m = Infinity;
        for (let j = Math.max(0, i - r); j <= Math.min(count - 1, i + r); j++) m = Math.min(m, sign * from[l * next + j * step]);
        to[l * next + i * step] = sign * m;
      }
    }
    return to;
  };
  return pass(pass(v, w, 1, h, w), h, w, w, 1);
}

/** The frame of the tube is dark. */
function isNight(dark: Uint8ClampedArray, w: number, h: number): boolean {
  const frame: number[] = [];
  for (let i = 0; i < w * h; i++) {
    if (i % w === 0 || i % w === w - 1 || i < w || i >= w * (h - 1)) frame.push(dark[4 * i] + dark[4 * i + 1] + dark[4 * i + 2]);
  }
  return median(frame) <= NIGHT;
}

/**
 * The glow of bright digits can reach the whole panel, and with a different strength in each. Then the
 * darkest digit still has a haze: what is soft in the tube and brighter than its darkest place. False if
 * there is none.
 */
function removeHaze(px: Uint16Array, rgba: Uint8ClampedArray[], w: number, h: number): boolean {
  const n = w * h;
  const dark = rgb565ToRgba(px);
  if (!isNight(dark, w, h)) return false; // only light on a dark tube is a glow
  let differs = 0; // pixels without two digits that agree on the colour
  for (let i = 0; i < 4 * n; i += 4) {
    let same = 0;
    for (const a of rgba) if (difference(a, dark, i) <= SAME) same++;
    if (same < 3) differs++;
  }
  if (differs < HAZE * n) return false;
  const r = Math.max(2, Math.round(0.04 * w)); // wider than a wire
  const out = new Uint8ClampedArray(4 * n).fill(255);
  for (let k = 0; k < 3; k++) {
    const v = Float32Array.from({ length: n }, (_, i) => dark[4 * i + k]);
    const soft = extremeAround(extremeAround(v, w, h, r, 1), w, h, r, -1);
    const floor = soft.slice().sort()[Math.floor(0.05 * n)];
    for (let i = 0; i < n; i++) out[4 * i + k] = v[i] - Math.max(0, soft[i] - floor);
  }
  px.set(rgbaTo565(out, w, h).px);
  return true;
}

/** Per pixel the digit closest to the background, or the darkest one (the lightest of dark digits). */
function extreme(digits: Image565[], rgba: Uint8ClampedArray[], ground?: Rgb): Uint16Array {
  const n = digits[0].px.length;
  const lum = rgba.map((a) => Uint16Array.from({ length: n }, (_, i) =>
    ground ? difference(a, ground, 4 * i, 0) : 2 * a[4 * i] + 5 * a[4 * i + 1] + a[4 * i + 2]));
  let sign = 1; // 1: bright digits, dark background
  if (!ground) {
    const all = new Uint16Array(n * digits.length);
    lum.forEach((l, k) => all.set(l, k * n));
    all.sort();
    const q = (share: number) => all[Math.floor(share * (all.length - 1))];
    if (q(0.5) - q(0.005) > q(0.995) - q(0.5)) sign = -1;
  }
  const px = new Uint16Array(n);
  for (let i = 0; i < n; i++) {
    let k = 0;
    for (let d = 1; d < digits.length; d++) if (sign * lum[d][i] < sign * lum[k][i]) k = d;
    px[i] = digits[k].px[i];
  }
  return px;
}

/**
 * A mesh, unlit segments or a picture behind the digits: not in the colour of the frame, nor as bright
 * as a digit, and the same in some digits.
 */
function hasStructure(px: Uint16Array, rgba: Uint8ClampedArray[], ground: Rgb): boolean {
  const n = px.length;
  const dark = rgb565ToRgba(px);
  const hist = new Uint32Array(766);
  for (const a of rgba) for (let i = 0; i < 4 * n; i += 4) hist[difference(a, ground, i, 0)]++;
  const top = strongest(hist, n * rgba.length);
  let count = 0;
  for (let i = 0; i < 4 * n; i += 4) {
    const d = difference(dark, ground, i, 0);
    if (d <= SAME || d >= CORE * top) continue;
    let same = 0;
    for (const a of rgba) if (difference(a, dark, i) <= SAME) same++;
    if (same > 2) count++;
  }
  return count > STRUCTURE * n;
}

/**
 * Replace what is left of the digits where all of them give light. An edge of the tube is there in
 * every digit, an edge of a digit is missing in some: the weakest step between two neighbouring pixels
 * is that of the tube. The picture with these steps is calculated from the frame inwards (Poisson
 * equation, successive over-relaxation). It loses fine structure, so it is only used where the estimate
 * is as bright as the digits or, without a `structure` like a mesh behind them, has a colour that no
 * other digit and no other part of the tube has.
 */
function replaceRests(px: Uint16Array, digits: Image565[], rgba: Uint8ClampedArray[], structure: boolean, ground?: Rgb): void {
  const { w, h } = digits[0];
  const n = w * h;
  const dark = rgb565ToRgba(px);
  const calc = new Float32Array(4 * n);
  const f = new Float32Array(n);
  const sums = [0, 1, 2].map(() => new Float32Array(n)); // what the four neighbours of a pixel differ from it
  const inner = Array.from({ length: n }, (_, i) => i).filter((i) => i % w > 0 && i % w < w - 1 && i >= w && i < n - w);
  /** Calculate the pixels in `list` from the ones around them. */
  const solve = (k: number, list: number[], relax: number) => {
    const sum = sums[k];
    for (let i = 0; i < n; i++) f[i] = dark[4 * i + k];
    for (let round = 0; round < ROUNDS; round++) {
      for (const i of list) f[i] += relax * ((f[i - 1] + f[i + 1] + f[i - w] + f[i + w] - sum[i]) / 4 - f[i]);
    }
    for (let i = 0; i < n; i++) calc[4 * i + k] = Math.min(255, Math.max(0, f[i]));
  };
  for (let k = 0; k < 3; k++) {
    const weakest = (at: number, step: number) => {
      let g = 255;
      for (const a of rgba) {
        const d = a[at + step] - a[at];
        if (d < 0 ? -d < Math.abs(g) : d < Math.abs(g)) g = d;
      }
      return g;
    };
    const sum = sums[k];
    for (let i = 0; i < n; i++) {
      if (i % w < w - 1) {
        const g = weakest(4 * i + k, 4);
        sum[i] += g;
        sum[i + 1] -= g;
      }
      if (i < n - w) {
        const g = weakest(4 * i + k, 4 * w);
        sum[i] += g;
        sum[i + w] -= g;
      }
    }
    solve(k, inner, 1.96); // the best factor grows with the size of the area
  }

  const hist = new Uint32Array(766);
  for (const a of rgba) for (let i = 0; i < 4 * n; i += 4) hist[Math.round(difference(a, calc, i))]++;
  const top = strongest(hist, n * digits.length);
  const agree = new Uint8Array(n); // digits with the estimated colour
  for (const a of rgba) for (let i = 0; i < n; i++) if (difference(a, dark, 4 * i) <= SAME) agree[i]++;
  // A wire keeps its step to the surroundings in every digit, also if their glow differs.
  const step = (a: Uint8ClampedArray) => {
    const v = Float32Array.from({ length: n }, (_, i) => a[4 * i] + a[4 * i + 1] + a[4 * i + 2]);
    const low = extremeAround(v, w, h, 3, 1);
    return v.map((x, i) => x - low[i]);
  };
  if (!ground && isNight(dark, w, h)) {
    const wire = step(dark);
    const steps = rgba.map(step);
    for (let i = 0; i < n; i++) {
      if (wire[i] <= SAME) continue;
      let same = 0;
      for (const s of steps) if (Math.abs(s[i] - wire[i]) <= Math.max(SAME, 0.3 * wire[i])) same++;
      agree[i] = Math.max(agree[i], same > 1 ? same : 0);
    }
  }
  const key = (i: number) => ((dark[i] >> 4) << 8) | ((dark[i + 1] >> 4) << 4) | (dark[i + 2] >> 4);
  const colors = new Uint32Array(4096); // of the tube: how often two digits agree on one
  for (let i = 0; i < n; i++) if (agree[i] > 1) colors[key(4 * i)]++;
  const rests = new Uint8Array(n);
  for (let i = 0; i < n; i++) {
    const rest = difference(dark, calc, 4 * i);
    if (rest > 2 * SAME && (rest >= CORE * top || (!structure && agree[i] < 2 && colors[key(4 * i)] <= n / 200))) rests[i] = 1;
  }
  if (ground) {
    const [flat] = rgbaTo565(Uint8Array.of(...ground, 255), 1, 1).px;
    // with the glow around them, as far as no three digits agree on it
    const list = inner.filter((i) => rests[i]);
    for (let p = 0; p < list.length; p++) {
      px[list[p]] = flat;
      for (const j of [list[p] - 1, list[p] + 1, list[p] - w, list[p] + w]) {
        if (rests[j] || agree[j] > 2 || difference(dark, ground, 4 * j, 0) <= SAME / 3) continue;
        if (j % w === 0 || j % w === w - 1 || j < w || j >= n - w) continue;
        rests[j] = 1;
        list.push(j);
      }
    }
    return;
  }
  // fill the rests and their soft edge from what is around them
  for (const sum of sums) sum.fill(0);
  const near = distance2(rests, w, h);
  const list = inner.filter((i) => near[i] <= 4);
  for (let k = 0; k < 3; k++) solve(k, list, 1.9);
  for (const i of list) {
    const [r, g, b] = [31, 63, 31].map((levels, k) => Math.round((calc[4 * i + k] / 255) * levels));
    px[i] = (r << 11) | (g << 5) | b;
  }
}

/** The colour of the background if the frame of the digits has one colour. */
function plainGround(rgba: Uint8ClampedArray[], w: number, h: number): Rgb | undefined {
  const edge = Math.max(2, Math.round(0.04 * w));
  const frame: number[] = [];
  for (let i = 0; i < w * h; i++) {
    const [x, y] = [i % w, Math.floor(i / w)];
    if (Math.min(x, y, w - 1 - x, h - 1 - y) < edge) frame.push(4 * i);
  }
  const color = [0, 1, 2].map((k) => median(rgba.flatMap((a) => frame.map((i) => a[i + k])))) as Rgb;
  let same = 0;
  for (const a of rgba) for (const i of frame) if (difference(a, color, i, 0) <= 2 * SAME) same++;
  return same >= PLAIN * frame.length * rgba.length ? color : undefined;
}

/** Sum of the differences over R, G, B between two pixels at the indices `i` and `j`. */
function difference(a: ArrayLike<number>, b: ArrayLike<number>, i: number, j = i): number {
  return Math.abs(a[i] - b[j]) + Math.abs(a[i + 1] - b[j + 1]) + Math.abs(a[i + 2] - b[j + 2]);
}

/**
 * Clear what is left of the digits on a background in one colour, such as the spots all of them
 * cover. Segments, a mesh or a glow take far more than 1 - FLAT of the panel, so those tubes stay as
 * they are, and so does a part that touches no digit, such as a logo.
 */
function clearRests(px: Uint16Array, digits: Image565[]): void {
  const { w, h } = digits[0];
  const n = w * h;
  const count = new Uint32Array(65536);
  for (const v of px) count[v]++;
  const ground = count.indexOf(count.reduce((a, b) => Math.max(a, b)));
  const back = rgb565ToRgba(px);
  const [r, g, b] = rgb565ToRgba(Uint16Array.of(ground));
  const other = Uint8Array.from(px, (_, i) =>
    Math.abs(back[4 * i] - r) + Math.abs(back[4 * i + 1] - g) + Math.abs(back[4 * i + 2] - b) > SAME ? 1 : 0);
  if (other.reduce((sum, v) => sum + v, 0) > (1 - FLAT) * n) return;

  const drawn = new Uint8Array(n); // a digit changes this pixel
  for (const digit of digits) {
    const a = rgb565ToRgba(digit.px);
    for (let i = 0; i < n; i++) {
      let diff = 0;
      for (let k = 0; k < 3; k++) diff += Math.abs(a[4 * i + k] - back[4 * i + k]);
      if (diff > SAME) drawn[i] = 1;
    }
  }
  for (let i = 0; i < n; i++) if (!other[i] && drawn[i]) px[i] = ground;
  for (let start = 0; start < n; start++) {
    if (!other[start]) continue;
    const part = [start]; // connected pixels
    other[start] = 0;
    let touched = false;
    for (let p = 0; p < part.length; p++) {
      const x = part[p] % w;
      const y = (part[p] - x) / w;
      for (let v = Math.max(0, y - 1); v <= Math.min(h - 1, y + 1); v++) {
        for (let u = Math.max(0, x - 1); u <= Math.min(w - 1, x + 1); u++) {
          const j = v * w + u;
          if (drawn[j]) touched = true;
          if (!other[j]) continue;
          other[j] = 0;
          part.push(j);
        }
      }
    }
    if (touched) for (const i of part) px[i] = ground;
  }
}

/**
 * Digits without a glow: two pixels inside the lit shape the contrast is high already, while a glow
 * starts far below (generated faces: 0.99 and up to 0.10 of the strongest contrast; coloured bricks
 * 0.56). The soft shadow of the LCD face counts as a glow (0.21, at 80 x 160 it is sharp).
 */
function isSharp(contrast: Uint16Array[], top: number, w: number, h: number): boolean {
  const ring: number[] = [];
  for (const c of contrast) {
    const depth = distance2(Uint8Array.from(c, (v) => (v > SAME ? 0 : 1)), w, h);
    depth.forEach((d, i) => d > 1 && d <= 4 && ring.push(c[i]));
  }
  return ring.length > 0 && median(ring) > SHARP * top;
}

/** Ordered dithering threshold (8x8 Bayer matrix), as dither565() in tools/facegen/common.py. */
function bayer(x: number, y: number): number {
  let v = 0;
  for (let bit = 0; bit < 3; bit++) {
    const bx = (x >> bit) & 1;
    const by = (y >> bit) & 1;
    v = v * 4 + (by ? 3 - bx : 2 * bx);
  }
  return (v + 0.5) / 64;
}

/**
 * Colon, AM and PM in the look of the digits, over the blank tube; undefined if no strokes are
 * found.
 */
export function makeSigns(digits: Image565[], blank: Image565): Map<number, Image565> | undefined {
  const { w, h } = blank;
  const n = w * h;
  const back = rgb565ToRgba(blank.px);
  const rgba = digits.map((i) => rgb565ToRgba(i.px));
  const contrast = rgba.map((a) => {
    const c = new Uint16Array(n);
    for (let i = 0; i < n; i++) for (let k = 0; k < 3; k++) c[i] += Math.abs(a[4 * i + k] - back[4 * i + k]);
    return c;
  });
  // the strongest contrast, ignoring a few stray pixels
  const hist = new Uint32Array(766);
  for (const c of contrast) for (const v of c) hist[v]++;
  const top = strongest(hist, n * digits.length);
  if (top < 24) return undefined;

  // size and place of the digits, width of their strokes
  const sharp = isSharp(contrast, top, w, h);
  const limit = top * (sharp ? DIM : CORE);
  let strokes = contrast.map((c) => Uint8Array.from(c, (v) => (v >= limit ? 1 : 0)));
  let mesh = false;
  if (!sharp) {
    // a mesh in front cuts the strokes into pieces: measure them with its gaps closed
    const r = Math.max(1, Math.round(0.03 * w));
    const closed = strokes.map((on) => Uint8Array.from(extremeAround(extremeAround(on, w, h, r, -1), w, h, r, 1)));
    const size = (list: Uint8Array[]) => list.reduce((sum, on) => sum + on.reduce((a, b) => a + b, 0), 0);
    mesh = size(closed) > MESH * size(strokes);
    if (mesh) strokes = closed;
  }
  const insides = strokes.map((on) => distance2(on.map((v) => 1 - v), w, h));
  const depths: number[] = [];
  let [x0, x1, y0, y1] = [w, -1, h, -1];
  let [model, best] = [0, -1]; // the digit with the brightest strokes, in one colour
  strokes.forEach((on, d) => {
    let [light, size] = [0, 0];
    for (let i = 0; i < n; i++) {
      if (!on[i]) continue;
      const x = i % w;
      const y = (i - x) / w;
      [x0, x1, y0, y1] = [Math.min(x0, x), Math.max(x1, x), Math.min(y0, y), Math.max(y1, y)];
      light += contrast[d][i];
      size++;
      const r = insides[d][i];
      // the middle line of a stroke: no neighbour is deeper
      if ([i - 1, i + 1, i - w, i + w].every((j) => !(insides[d][j] > r))) depths.push(Math.sqrt(r));
    }
    if (size && light / size > best) [model, best] = [d, light / size];
  });
  if (!depths.length) return undefined;

  // Colour by the distance from the edge of a stroke: bin b holds the distances b - mid ..
  // b - mid + 1, negative inside. Inside it is the colour itself, of the strongest quarter
  // (a mesh or a grid in front dims the rest); outside the change against the blank tube.
  const mid = w;
  const bins: number[][] = Array.from({ length: 2 * w }, () => []);
  const outside = distance2(strokes[model], w, h);
  for (let i = 0; i < n; i++) {
    const b = mid + Math.floor(strokes[model][i] ? -Math.sqrt(insides[model][i]) : Math.sqrt(outside[i]) - 1);
    if (b >= 0 && b < 2 * w) bins[b].push(i);
  }
  const course = bins.map((list, b): Rgb => {
    if (b < mid || mesh) list = list.sort((i, j) => contrast[model][j] - contrast[model][i]).slice(0, Math.ceil(list.length / (b < mid ? 4 : 2)));
    return [0, 1, 2].map((k) => list.reduce((s, i) => s + rgba[model][4 * i + k] - (b < mid ? 0 : back[4 * i + k]), 0) / (list.length || 1)) as Rgb;
  });
  if (sharp) {
    // no course to follow: the most frequent bright colour, not a mix of differently coloured parts
    const groups = new Map<number, number[]>();
    for (let i = 0; i < n; i++) {
      if (contrast[model][i] < top * CORE) continue;
      const key = [0, 1, 2].reduce((v, k) => v * 8 + (rgba[model][4 * i + k] >> 5), 0);
      const group = groups.get(key);
      if (group) group.push(i);
      else groups.set(key, [i]);
    }
    const list = [...groups.values()].reduce((a, b) => (b.length > a.length ? b : a), []);
    if (list.length) course.fill([0, 1, 2].map((k) => list.reduce((v, i) => v + rgba[model][4 * i + k], 0) / list.length) as Rgb, 0, mid);
  }
  const texture = sharp && isColourful(rgba, contrast, top * CORE) ? contrast.map((c) => material(c, top * INK, w, h)) : undefined;
  const half = median(depths, true); // half the width of a stroke; cracks and dirt count little
  let inner = 1; // the deepest bin with enough pixels; what is thicker than a stroke is filled with it
  while (inner < half && bins[mid - inner - 1].length >= 20) inner++;
  const at = (dist: number, k: number, lo: number, hi: number) => {
    const b = Math.min(Math.max(mid + dist - 0.5, lo), hi); // between the middles of two bins
    const j = Math.min(Math.floor(b), hi - 1);
    return hi > lo ? course[j][k] * (1 - (b - j)) + course[j + 1][k] * (b - j) : course[lo][k];
  };
  // A small sign gives less light than the long strokes around the same spot of a digit, and its glow
  // ends inside the panel.
  const reach = 0.5 * w;
  const fade = (dist: number) => (dist <= 0 ? 1 : Math.max(0, 1 - dist / reach) ** 1.5);

  /** Draw the parts of a sign: lines with round ends, 2 * radius wide. */
  const draw = (parts: Line[][], radius: number): Image565 => {
    const lines = parts.flat();
    const paint = texture && cutFrom(texture, parts, radius, w, h);
    const deeper = Math.max(1, half / radius); // thin lines get the middle of a stroke as well
    const px = new Uint16Array(n);
    for (let i = 0; i < n; i++) {
      const x = i % w;
      const y = (i - x) / w;
      let dist = Infinity;
      for (const l of lines) dist = Math.min(dist, lineDistance(l, x, y));
      dist -= radius;
      const share = fade(dist);
      if (share === 0) {
        px[i] = blank.px[i];
        continue;
      }
      const cover = Math.min(1, Math.max(0, 0.5 - dist)); // share of the pixel inside the sign
      const t = bayer(x, y);
      const [r, g, b] = [31, 63, 31].map((levels, k) => {
        const outer = back[4 * i + k] + (sharp ? 0 : at(dist, k, mid, 2 * w - 2) * share);
        const core = paint?.[i] ? rgba[paint[i][0]][4 * paint[i][1] + k] : at(Math.min(dist, 0) * deeper, k, mid - inner, mid - 1);
        const v = Math.min(255, Math.max(0, outer * (1 - cover) + core * cover));
        return Math.min(levels, Math.floor((v / 255) * levels + t));
      });
      px[i] = (r << 11) | (g << 5) | b;
    }
    return { w, h, px };
  };

  const cx = (x0 + x1) / 2;
  const cy = (y0 + y1) / 2;
  const dots = DOTS_V.map((v) => y0 + v * (y1 - y0)).map((y): Line[] => [[cx, y, cx, y]]);
  const pen = Math.min(Math.max(0.85 * half, 0.012 * w), 0.028 * w);
  // the letters are nearly as wide as the panel: in its middle, also with digits off centre
  const dot = sharp ? dotSize(strokes, w, h) : undefined;
  const word = (text: string) => {
    if (!dot) return draw(letterLines(text, (w - 1) / 2, cy, w), pen);
    const pitch = (0.9 * w) / 11; // two letters and a gap
    const parts = [...text].map((c, k) => DOT_LETTERS[c].flatMap((row, v) => [...row].flatMap((on, u): Line[] => {
      const [x, y] = [(w - 1) / 2 + (u + 6 * k - 5) * pitch, cy + (v - 3) * pitch];
      return on === '#' ? [[x, y, x, y]] : [];
    })));
    return draw(parts, (pitch * dot) / 2);
  };
  return new Map([
    [CODE_COLON, draw(dots, Math.min(Math.max(1.4 * half, 0.04 * w), 0.09 * w))],
    [CODE_AM, word('AM')],
    [CODE_PM, word('PM')],
  ]);
}

/** The strokes have more than one colour, not only a brighter and a darker tone. */
function isColourful(rgba: Uint8ClampedArray[], contrast: Uint16Array[], level: number): boolean {
  const hues: Rgb[] = [];
  contrast.forEach((c, d) => c.forEach((v, i) => {
    if (v < level || i % 3) return;
    const p = [0, 1, 2].map((k) => rgba[d][4 * i + k]);
    const grey = (p[0] + p[1] + p[2]) / 3;
    hues.push(p.map((x) => x - grey) as Rgb);
  }));
  if (!hues.length) return false;
  const mean = [0, 1, 2].map((k) => hues.reduce((sum, p) => sum + p[k], 0) / hues.length);
  return median(hues.map((p) => difference(p, mean, 0))) > COLOURFUL;
}

/** The pixels of a digit with a colour of their own, without the mixed ones at its edges. */
function material(contrast: Uint16Array, level: number, w: number, h: number): Uint8Array {
  const on = Uint8Array.from(contrast, (v) => (v >= level ? 1 : 0));
  const inside = distance2(on.map((v) => 1 - v), w, h);
  const core = on.map((v, i) => (v && inside[i] > 2 ? 1 : 0));
  const size = (a: Uint8Array) => a.reduce((sum, v) => sum + v, 0);
  return size(core) > 0.3 * size(on) ? core : on;
}

/**
 * Cut the parts of a sign out of multicoloured digits: for each part the digit and the shift that cover
 * it best, a different digit for each part if possible. Returns [digit, pixel] for each pixel.
 */
function cutFrom(ink: Uint8Array[], parts: Line[][], radius: number, w: number, h: number): [number, number][] {
  const from: [number, number][] = [];
  const used = new Set<number>();
  for (const lines of parts) {
    const pixels: number[] = [];
    for (let i = 0; i < w * h; i++) {
      if (lines.some((l) => lineDistance(l, i % w, Math.floor(i / w)) < radius + 1)) pixels.push(i);
    }
    const some = pixels.filter((_, k) => k % 5 === 0);
    const fits = ink.map((on, digit) => {
      let best = { digit, share: -1, dx: 0, dy: 0 };
      for (let dy = -Math.round(0.06 * h); dy <= 0.06 * h; dy += 3) {
        for (let dx = -Math.round(0.35 * w); dx <= 0.35 * w; dx += 3) {
          let hit = 0;
          for (const i of some) {
            const [x, y] = [(i % w) + dx, Math.floor(i / w) + dy];
            if (x >= 0 && x < w && y >= 0 && y < h) hit += on[y * w + x];
          }
          const share = hit / some.length - 0.1 * (Math.abs(dx) / w + Math.abs(dy) / h); // rather close by
          if (share > best.share) best = { digit, share, dx, dy };
        }
      }
      return best;
    }).sort((a, b) => b.share - a.share);
    const { digit, dx, dy } = fits.find((f) => !used.has(f.digit) && f.share > 0.85 * fits[0].share) ?? fits[0];
    used.add(digit);
    const all: number[] = [];
    ink[digit].forEach((on, i) => on && all.push(i));
    if (!all.length) continue;
    for (const i of pixels) {
      const [x, y] = [(i % w) + dx, Math.floor(i / w) + dy];
      let to = y * w + x;
      if (x < 0 || x >= w || y < 0 || y >= h || !ink[digit][to]) {
        let near = Infinity; // the closest pixel of a stroke
        for (const j of all) {
          const d = ((j % w) - x) ** 2 + (Math.floor(j / w) - y) ** 2;
          if (d < near) [near, to] = [d, j];
        }
      }
      from[i] = [digit, to];
    }
  }
  return from;
}

/** Diameter of the dots as a share of their distance if the digits are made of separate round dots. */
function dotSize(strokes: Uint8Array[], w: number, h: number): number | undefined {
  const dots: { x: number; y: number; size: number; digit: number }[] = [];
  let odd = 0; // area of parts that are no dots
  let area = 0;
  strokes.forEach((on, digit) => {
    const left = on.slice();
    for (let start = 0; start < w * h; start++) {
      if (!left[start]) continue;
      const part = [start];
      left[start] = 0;
      for (let p = 0; p < part.length; p++) {
        const x = part[p] % w;
        for (const j of [x > 0 ? part[p] - 1 : -1, x < w - 1 ? part[p] + 1 : -1, part[p] - w, part[p] + w]) {
          if (left[j]) {
            left[j] = 0;
            part.push(j);
          }
        }
      }
      const xs = part.map((i) => i % w);
      const ys = part.map((i) => Math.floor(i / w));
      const [l, r, t, b] = [Math.min(...xs), Math.max(...xs), Math.min(...ys), Math.max(...ys)];
      const [bw, bh] = [r - l + 1, b - t + 1];
      area += part.length;
      if (Math.abs(bw - bh) <= 1 + 0.15 * bw && bw < 0.2 * w && part.length > 0.68 * bw * bh) dots.push({ x: (l + r) / 2, y: (t + b) / 2, size: (bw + bh) / 2, digit });
      else odd += part.length;
    }
  });
  if (dots.length < 7 * strokes.length || odd > 0.1 * area) return undefined;
  const size = median(dots.map((d) => d.size));
  const pitch = median(dots.map((a) => Math.min(...dots.filter((b) => b !== a && b.digit === a.digit).map((b) => Math.hypot(a.x - b.x, a.y - b.y)))));
  return Number.isFinite(pitch) ? Math.min(0.95, size / pitch) : undefined;
}

/** Add the missing blank, colon, AM and PM to a set with all ten digits. Returns the codes added. */
export function addMissingSigns(images: Map<number, Image565>): number[] {
  const digits = [...Array(10).keys()].map((d) => images.get(0x30 + d));
  const missing = [CODE_COLON, CODE_AM, CODE_PM].filter((c) => !images.has(c));
  if (digits.some((d) => !d) || !missing.length) return [];
  const blank = images.get(CODE_BLANK) ?? makeBlank(digits as Image565[]);
  const signs = makeSigns(digits as Image565[], blank);
  if (!signs) return [];
  if (!images.has(CODE_BLANK)) {
    images.set(CODE_BLANK, blank); // else the colon would blink against a black tube
    missing.unshift(CODE_BLANK);
  }
  for (const c of missing) if (c !== CODE_BLANK) images.set(c, signs.get(c)!);
  return missing;
}
