// SPDX-License-Identifier: GPL-3.0-or-later
// Signs an image set has no picture for, made from its digits (P8.3): the colon and AM / PM of the
// four-digit clock and the blank tube behind them. The look is measured, not guessed: how the colour
// changes from the middle of a stroke over its edge into the glow. The signs get the same course.

import { type Image565, rgb565ToRgba } from './etf.ts';

export const CODE_BLANK = 0x20;
export const CODE_COLON = 0x3a;
export const CODE_AM = 0xe000;
export const CODE_PM = 0xe001;

const DOTS_V = [0.32, 0.68]; // height of the dots in the digit box, as in tools/facegen
const CORE = 0.6; // pixels with this share of the strongest contrast belong to a stroke
const SHARP = 0.35; // digits without a glow have more contrast than this right behind their edge
const DIM = 0.2; // as CORE, for digits without a glow: dark parts belong to a stroke as well
const SAME = 24; // colours closer than this (sum over R, G, B) are the same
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

/** Right half of an ellipse, from the top to the bottom. */
function arc(cx: number, cy: number, rx: number, ry: number): [number, number][] {
  return Array.from({ length: 13 }, (_, i) => {
    const a = (Math.PI * i) / 12 - Math.PI / 2;
    return [cx + rx * Math.cos(a), cy + ry * Math.sin(a)];
  });
}

/** Two letters as lines in a box around (cx, cy), 0.64 x 0.38 panel widths. */
function letterLines(text: string, cx: number, cy: number, w: number): Line[] {
  const width = 0.41; // of one letter, the rest is the space between them
  const at = (i: number, [u, v]: [number, number]) => [cx + (i * (1 - width) + u * width - 0.5) * 0.64 * w, cy + (v - 0.5) * 0.38 * w];
  return [...text].flatMap((c, i) => LETTERS[c].flatMap((s) => s.slice(1).map((p, k) => [...at(i, s[k]), ...at(i, p)] as Line)));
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

const median = (v: number[]) => v.sort((a, b) => a - b)[v.length >> 1];

/**
 * The unlit tube, estimated from the digits: per pixel the darkest digit (the lightest one on faces
 * with dark digits). Where every digit gives light some of it stays; on a plain background it is
 * removed. A picture of the blank tube in the set is better.
 */
export function makeBlank(digits: Image565[]): Image565 {
  const { w, h } = digits[0];
  const n = w * h;
  const lum = digits.map(({ px }) => {
    const a = rgb565ToRgba(px);
    return Uint16Array.from({ length: n }, (_, i) => 2 * a[4 * i] + 5 * a[4 * i + 1] + a[4 * i + 2]);
  });
  const all = new Uint16Array(n * digits.length);
  lum.forEach((l, k) => all.set(l, k * n));
  all.sort();
  const q = (share: number) => all[Math.floor(share * (all.length - 1))];
  const sign = q(0.5) - q(0.005) <= q(0.995) - q(0.5) ? 1 : -1; // 1: bright digits, dark background
  const px = new Uint16Array(n);
  for (let i = 0; i < n; i++) {
    let k = 0;
    for (let d = 1; d < digits.length; d++) if (sign * lum[d][i] < sign * lum[k][i]) k = d;
    px[i] = digits[k].px[i];
  }
  clearRests(px, digits);
  return { w, h, px };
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
  let top = 765;
  for (let seen = 0; top > 0; top--) {
    seen += hist[top];
    if (seen > (n * digits.length) / 200) break;
  }
  if (top < 24) return undefined;

  // size and place of the digits, width of their strokes
  const sharp = isSharp(contrast, top, w, h);
  const limit = top * (sharp ? DIM : CORE);
  const strokes = contrast.map((c) => Uint8Array.from(c, (v) => (v >= limit ? 1 : 0)));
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
    if (b < mid) list = list.sort((i, j) => contrast[model][j] - contrast[model][i]).slice(0, (list.length + 3) >> 2);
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
  const half = median(depths); // half the width of a stroke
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

  /** Draw lines with round ends, 2 * radius wide. */
  const draw = (lines: Line[], radius: number): Image565 => {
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
        const core = at(Math.min(dist, 0) * deeper, k, mid - inner, mid - 1);
        const v = Math.min(255, Math.max(0, outer * (1 - cover) + core * cover));
        return Math.min(levels, Math.floor((v / 255) * levels + t));
      });
      px[i] = (r << 11) | (g << 5) | b;
    }
    return { w, h, px };
  };

  const cx = (x0 + x1) / 2;
  const cy = (y0 + y1) / 2;
  const dots = DOTS_V.map((v) => y0 + v * (y1 - y0)).map((y): Line => [cx, y, cx, y]);
  const pen = Math.min(Math.max(0.85 * half, 0.012 * w), 0.028 * w);
  // the letters are nearly as wide as the panel: in its middle, also with digits off centre
  return new Map([
    [CODE_COLON, draw(dots, Math.min(Math.max(1.4 * half, 0.04 * w), 0.09 * w))],
    [CODE_AM, draw(letterLines('AM', (w - 1) / 2, cy, w), pen)],
    [CODE_PM, draw(letterLines('PM', (w - 1) / 2, cy, w), pen)],
  ]);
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
