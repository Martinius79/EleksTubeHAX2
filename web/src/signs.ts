// SPDX-License-Identifier: GPL-3.0-or-later
// Signs an image set has no picture for, made from its digits (P8.3): the colon of the four-digit
// clock and the blank tube it blinks over. The look is measured, not guessed: how the colour
// changes from the middle of a stroke over its edge into the glow. Two dots get the same course.

import { type Image565, rgb565ToRgba } from './etf.ts';

export const CODE_BLANK = 0x20;
export const CODE_COLON = 0x3a;

const DOTS_V = [0.32, 0.68]; // height of the dots in the digit box, as in tools/facegen
const CORE = 0.6; // pixels with this share of the strongest contrast belong to a stroke

type Rgb = [number, number, number];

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
 * with dark digits). Some glow stays where every digit gives light; a picture of the blank tube in
 * the set is better.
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
  return { w, h, px };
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

/** A colon in the look of the digits, over the blank tube; undefined if no strokes are found. */
export function makeColon(digits: Image565[], blank: Image565): Image565 | undefined {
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
  const strokes = contrast.map((c) => Uint8Array.from(c, (v) => (v >= top * CORE ? 1 : 0)));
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
  const half = median(depths); // half the width of a stroke
  const radius = Math.min(Math.max(1.4 * half, 0.04 * w), 0.09 * w);
  let inner = 1; // the deepest bin with enough pixels; a dot thicker than a stroke is filled with it
  while (inner < half && bins[mid - inner - 1].length >= 20) inner++;
  const at = (dist: number, k: number, lo: number, hi: number) => {
    const b = Math.min(Math.max(mid + dist - 0.5, lo), hi); // between the middles of two bins
    const j = Math.min(Math.floor(b), hi - 1);
    return hi > lo ? course[j][k] * (1 - (b - j)) + course[j + 1][k] * (b - j) : course[lo][k];
  };
  // A dot gives less light than the long strokes around the same spot of a digit, and its glow
  // ends inside the panel.
  const reach = 0.5 * w;
  const fade = (dist: number) => (dist <= 0 ? 1 : Math.max(0, 1 - dist / reach) ** 1.5);

  const cx = (x0 + x1) / 2;
  const cy = DOTS_V.map((v) => y0 + v * (y1 - y0));
  const px = new Uint16Array(n);
  for (let i = 0; i < n; i++) {
    const x = i % w;
    const y = (i - x) / w;
    const dist = Math.min(...cy.map((c) => Math.hypot(x - cx, y - c))) - radius;
    const share = fade(dist);
    if (share === 0) {
      px[i] = blank.px[i];
      continue;
    }
    const cover = Math.min(1, Math.max(0, 0.5 - dist)); // share of the pixel inside the dot
    const t = bayer(x, y);
    const [r, g, b] = [31, 63, 31].map((levels, k) => {
      const outer = back[4 * i + k] + at(dist, k, mid, 2 * w - 2) * share;
      const v = Math.min(255, Math.max(0, outer * (1 - cover) + at(dist, k, mid - inner, mid - 1) * cover));
      return Math.min(levels, Math.floor((v / 255) * levels + t));
    });
    px[i] = (r << 11) | (g << 5) | b;
  }
  return { w, h, px };
}

/** Add the missing blank and colon to a set with all ten digits. Returns the codes added. */
export function addMissingSigns(images: Map<number, Image565>): number[] {
  const digits = [...Array(10).keys()].map((d) => images.get(0x30 + d));
  if (digits.some((d) => !d) || images.has(CODE_COLON)) return [];
  const added: number[] = [];
  const blank = images.get(CODE_BLANK) ?? makeBlank(digits as Image565[]);
  const colon = makeColon(digits as Image565[], blank);
  if (!colon) return [];
  if (!images.has(CODE_BLANK)) {
    images.set(CODE_BLANK, blank); // else the colon would blink against a black tube
    added.push(CODE_BLANK);
  }
  images.set(CODE_COLON, colon);
  added.push(CODE_COLON);
  return added;
}
