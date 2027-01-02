// SPDX-License-Identifier: GPL-3.0-or-later
// One picture with all digits, cut into the images of a clock face (P8.21). Two kinds are known:
// digits on an even background (found by the gaps between them, as in tools/face_sheet.py) and
// finished digit images glued together without a gap or with an even gap. Which digit is where comes
// from the order of the places; the shapes decide between the usual orders (0-9 or 1-9, 0).

import { type Image565, rgb565ToRgba, rgbaTo565 } from './etf.ts';
import { CODE_AM, CODE_BLANK, CODE_COLON, CODE_PM, makeBlank } from './signs.ts';

const CONTRAST = 0.35; // share of the strongest contrast that belongs to a digit, not to its glow
const NEAR = 45; // colours closer than this (sum over R, G, B) are the background
const FILL_H = 0.8; // height of the digits in the image, if they are cut out of an even background
const FILL_W = 0.86; // greatest width of a digit in the image
const TILE = [0.42, 0.72]; // width / height of a glued digit image
const PANELS = [135 / 240, 80 / 160]; // usual width / height
const UNUSUAL = 5; // an unusual order of the digits must fit better by this much

/**
 * Share of ink (1-8 of 9) in 4x6 fields of the box around the digits 0-9. Averages of the faces of
 * tools/facegen and of digits from an image AI (docs/FACE_PROMPTS.md), with small distortions.
 */
const SHAPES = [
  '255253356226622653353552',
  '144125521351136113622453',
  '355343351244245135225664',
  '355332351353124542363553',
  '113324533553546434651153',
  '465343115653223642363563',
  '254254226552643663363553',
  '565522451152134114412431',
  '354353353653545562263653',
  '364263366336255622443552',
];
const GRID_W = 4;
const GRID_H = 6;

type Box = [number, number, number, number]; // x0, y0, x1, y1
type Span = [number, number];

export interface Picture {
  rgba: Uint8ClampedArray;
  w: number;
  h: number;
}

export interface Sheet {
  images: Map<number, Image565>;
  cols: number;
  rows: number;
  /** false: the order of the digits is a guess, the user should have a look */
  sure: boolean;
}

export class SheetError extends Error {}

const middle = (v: number[]) => v.sort((a, b) => a - b)[v.length >> 1];
const spread = (v: number[]) => Math.max(...v) - Math.min(...v);

/** Runs of at least `min` lines with more than `noise` pixels. */
function spans(count: ArrayLike<number>, noise: number, min: number): Span[] {
  const out: Span[] = [];
  let start = -1;
  for (let i = 0; i <= count.length; i++) {
    const on = i < count.length && count[i] > noise;
    if (on && start < 0) start = i;
    if (!on && start >= 0) {
      if (i - start >= min) out.push([start, i]);
      start = -1;
    }
  }
  return out;
}

/** Join the parts with the smallest gaps until `count` are left; `cost`: joined gap / kept gap. */
function join(parts: Span[], count: number): { parts: Span[]; cost: number } | undefined {
  if (parts.length < count) return undefined;
  const p = parts.map((s) => [...s] as Span);
  let joined = 0;
  while (p.length > count) {
    let k = 0;
    for (let i = 1; i < p.length - 1; i++) if (p[i + 1][0] - p[i][1] < p[k + 1][0] - p[k][1]) k = i;
    joined = p[k + 1][0] - p[k][1];
    p[k][1] = p[k + 1][1];
    p.splice(k + 1, 1);
  }
  let kept = Infinity;
  for (let i = 1; i < p.length; i++) kept = Math.min(kept, p[i][0] - p[i - 1][1]);
  return { parts: p, cost: p.length > 1 ? joined / kept : 0 };
}

/** Median colour of the border of the picture. */
function borderColour({ rgba, w, h }: Picture): number[] {
  const edge = Math.max(2, Math.floor(h / 60));
  const c: number[][] = [[], [], []];
  for (let y = 0; y < h; y++) {
    const inside = y >= edge && y < h - edge;
    for (let x = 0; x < w; x++) {
      if (inside && x === edge) x = Math.max(x, w - edge);
      for (let k = 0; k < 3; k++) c[k].push(rgba[4 * (y * w + x) + k]);
    }
  }
  return c.map(middle);
}

interface Found {
  boxes: Box[];
  cols: number;
  rows: number;
  cost: number;
}

/** Ten digits, or ten and a colon, by the gaps between them. */
function findDigits(on: Uint8Array, w: number, h: number): Found | undefined {
  const stray = Math.max(1, Math.floor(w / 600));
  const lines = new Uint32Array(h);
  for (let i = 0; i < on.length; i++) lines[(i / w) | 0] += on[i];
  const rowParts = spans(lines, stray, Math.max(2, h / 100));
  let best: Found | undefined;
  const columns = new Map<string, Span[]>();
  for (const n of [10, 11]) {
    for (let cols = 1; cols <= n; cols++) {
      const rows = Math.ceil(n / cols);
      const r = join(rowParts, rows);
      if (!r || r.cost > 0.9) continue;
      let cost = r.cost;
      const boxes: Box[] = [];
      for (let i = 0; i < rows; i++) {
        const [y0, y1] = r.parts[i];
        let parts = columns.get(`${y0}-${y1}`);
        if (!parts) {
          const count = new Uint32Array(w);
          for (let y = y0; y < y1; y++) for (let x = 0; x < w; x++) count[x] += on[y * w + x];
          parts = spans(count, Math.max(1, Math.floor((y1 - y0) / 200)), Math.max(1, w / 300));
          columns.set(`${y0}-${y1}`, parts);
        }
        const c = join(parts, Math.min(cols, n - i * cols));
        if (!c) break;
        cost = Math.max(cost, c.cost);
        for (const [x0, x1] of c.parts) {
          const has = (y: number) => {
            for (let x = x0; x < x1; x++) if (on[y * w + x]) return true;
            return false;
          };
          let [t, b] = [y0, y1];
          while (t < b - 1 && !has(t)) t++;
          while (b > t + 1 && !has(b - 1)) b--;
          boxes.push([x0, t, x1, b]);
        }
      }
      if (boxes.length !== n) continue;
      const digits = boxes.slice(0, 10);
      const wide = digits.map((b) => b[2] - b[0]).sort((a, b) => a - b);
      const tall = digits.map((b) => b[3] - b[1]).sort((a, b) => a - b);
      // two digits that touch, or something that is no digit
      if (wide[9] > 2.2 * wide[5] || tall[0] < 0.7 * tall[9] || tall[9] < 0.8 * wide[5]) continue;
      cost += (1 - tall[0] / tall[9]) + 0.3 * Math.max(0, wide[9] / wide[5] - 1.3);
      // the eleventh has to look like a colon: narrow and not taller than the digits
      if (n === 11 && (boxes[10][2] - boxes[10][0] > 0.8 * wide[5] || boxes[10][3] - boxes[10][1] > 1.05 * tall[9])) continue;
      if (!best || cost < best.cost) best = { boxes, cols, rows, cost };
    }
  }
  return best && best.cost < 1 ? best : undefined;
}

/** The boxes are whole images with a gap between them, not digits. */
function areFrames(f: Found, on: Uint8Array, w: number): boolean {
  const ws = f.boxes.map((b) => b[2] - b[0]);
  const hs = f.boxes.map((b) => b[3] - b[1]);
  if (spread(ws) > 0.04 * Math.max(...ws) + 2 || spread(hs) > 0.04 * Math.max(...hs) + 2) return false;
  if (ws[0] / hs[0] < TILE[0] || ws[0] / hs[0] > TILE[1]) return false;
  return f.boxes.every(([x0, y0, x1, y1]) => {
    let hit = 0;
    for (let x = x0; x < x1; x++) hit += on[(y0 + 1) * w + x] + on[(y1 - 2) * w + x];
    for (let y = y0; y < y1; y++) hit += on[y * w + x0 + 1] + on[y * w + x1 - 2];
    return hit > 0.85 * 2 * (x1 - x0 + y1 - y0);
  });
}

/** Even grids of 10 to 15 places for images with a likely shape. */
function grids(w: number, h: number): { cols: number; rows: number; off: number }[] {
  const out: { cols: number; rows: number; off: number }[] = [];
  for (let cols = 1; cols <= 14; cols++) {
    for (let rows = 1; rows * cols <= 15; rows++) {
      // ten digits, colon, blank, AM and PM; no empty row at the end
      if (cols * rows < 10 || (cols > 1 && rows > 1 && cols * rows - cols >= 11)) continue;
      const ratio = w / cols / (h / rows);
      if (ratio < TILE[0] || ratio > TILE[1]) continue;
      out.push({ cols, rows, off: Math.min(...PANELS.map((p) => Math.abs(ratio / p - 1))) });
    }
  }
  return out;
}

/** Share of the seams between the places that is ink. */
function seamInk(on: Uint8Array, w: number, h: number, cols: number, rows: number): number {
  let hit = 0;
  for (let c = 1; c < cols; c++) for (let y = 0; y < h; y++) hit += on[y * w + Math.round((c * w) / cols)];
  for (let r = 1; r < rows; r++) for (let x = 0; x < w; x++) hit += on[Math.round((r * h) / rows) * w + x];
  return hit / ((cols - 1) * h + (rows - 1) * w);
}

/** Share of the border of the picture that is ink. */
function edgeInk(on: Uint8Array, w: number, h: number): number {
  let hit = 0;
  for (let x = 0; x < w; x++) hit += on[x] + on[(h - 1) * w + x];
  for (let y = 0; y < h; y++) hit += on[y * w] + on[y * w + w - 1];
  return hit / (2 * (w + h));
}

/** Images of the usual shape glued together: nothing on the seams, all digits at the same height. */
function isGlued(on: Uint8Array, w: number, h: number, cols: number, rows: number): boolean {
  if (seamInk(on, w, h, cols, rows) > 0.01) return false;
  const [cw, ch] = [w / cols, h / rows];
  const tops: number[] = [];
  const ends: number[] = [];
  for (let i = 0; i < 10; i++) {
    const [c, r] = [i % cols, Math.floor(i / cols)];
    const lines = new Uint32Array(Math.floor(ch));
    for (let y = 0; y < lines.length; y++) {
      const o = Math.floor(r * ch + y) * w;
      for (let x = Math.ceil(c * cw); x < Math.floor((c + 1) * cw); x++) lines[y] += on[o + x];
    }
    const s = spans(lines, 1, 2);
    if (!s.length) return false;
    tops.push(s[0][0] / ch);
    ends.push(s[s.length - 1][1] / ch);
  }
  return spread(tops) < 0.1 && spread(ends) < 0.1 && Math.max(...ends) - Math.min(...tops) > 0.5;
}

/** Even grid of glued images; neighbours with the same background speak for a grid. */
function findGrid({ rgba, w, h }: Picture): { cols: number; rows: number } | undefined {
  let best: { cols: number; rows: number; cost: number } | undefined;
  for (const { cols, rows, off } of grids(w, h)) {
    const [cw, ch] = [w / cols, h / rows];
    // mean difference of a place to the next one, at the border of the places
    let sum = 0;
    let n = 0;
    for (let i = 0; i < 9; i++) {
      const at = (k: number, u: number, v: number) => {
        const x = Math.min(w - 1, Math.floor(((k % cols) + u) * cw));
        const y = Math.min(h - 1, Math.floor((Math.floor(k / cols) + v) * ch));
        return 4 * (y * w + x);
      };
      for (let s = 0; s < 96; s++) {
        const t = ((s % 24) + 0.5) / 24;
        const [u, v] = [[t, 0.02], [t, 0.98], [0.03, t], [0.97, t]][Math.floor(s / 24)];
        const [a, b] = [at(i, u, v), at(i + 1, u, v)];
        for (let k = 0; k < 3; k++) sum += Math.min(80, Math.abs(rgba[a + k] - rgba[b + k]));
        n += 3;
      }
    }
    const cost = sum / n / 80 + 5 * off;
    if (!best || cost < best.cost) best = { cols, rows, cost };
  }
  return best;
}

function gridBoxes(w: number, h: number, cols: number, rows: number): Box[] {
  return [...Array(cols * rows).keys()].map((i) => {
    const [c, r] = [i % cols, Math.floor(i / cols)];
    return [(c * w) / cols, (r * h) / rows, ((c + 1) * w) / cols, ((r + 1) * h) / rows];
  });
}

/** Part of the picture (may reach over its border) in the size w x h. */
function resample(p: Picture, [x0, y0, x1, y1]: Box, w: number, h: number): Float32Array {
  const out = new Float32Array(w * h * 3);
  const [sx, sy] = [(x1 - x0) / w, (y1 - y0) / h];
  const [nx, ny] = [Math.max(1, Math.ceil(sx)), Math.max(1, Math.ceil(sy))];
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      const o = 3 * (y * w + x);
      for (let j = 0; j < ny; j++) {
        const fy = Math.min(p.h - 1, Math.max(0, y0 + (y + (j + 0.5) / ny) * sy - 0.5));
        const iy = Math.min(p.h - 1, Math.floor(fy));
        const dy = iy + 1 < p.h ? p.w : 0;
        for (let i = 0; i < nx; i++) {
          const fx = Math.min(p.w - 1, Math.max(0, x0 + (x + (i + 0.5) / nx) * sx - 0.5));
          const ix = Math.floor(fx);
          const dx = ix + 1 < p.w ? 1 : 0;
          const a = iy * p.w + ix;
          const [u, v] = [fx - ix, fy - iy];
          for (let k = 0; k < 3; k++) {
            const upper = p.rgba[4 * a + k] * (1 - u) + p.rgba[4 * (a + dx) + k] * u;
            const lower = p.rgba[4 * (a + dy) + k] * (1 - u) + p.rgba[4 * (a + dy + dx) + k] * u;
            out[o + k] += (upper * (1 - v) + lower * v) / (nx * ny);
          }
        }
      }
    }
  }
  return out;
}

function toImage(rgb: Float32Array, w: number, h: number): Image565 {
  const rgba = new Uint8ClampedArray(w * h * 4).fill(255);
  for (let i = 0; i < w * h; i++) for (let k = 0; k < 3; k++) rgba[4 * i + k] = rgb[3 * i + k];
  return rgbaTo565(rgba, w, h);
}

/** A whole image: as large as fits, centred on the colour of its corner. */
function cutTile(p: Picture, box: Box, w: number, h: number): Image565 {
  const scale = Math.min(w / (box[2] - box[0]), h / (box[3] - box[1]));
  const tw = Math.min(w, Math.max(1, Math.round((box[2] - box[0]) * scale)));
  const th = Math.min(h, Math.max(1, Math.round((box[3] - box[1]) * scale)));
  const part = resample(p, box, tw, th);
  const out = new Float32Array(w * h * 3);
  for (let i = 0; i < out.length; i++) out[i] = part[i % 3];
  const [ox, oy] = [(w - tw) >> 1, (h - th) >> 1];
  for (let y = 0; y < th; y++) out.set(part.subarray(3 * y * tw, 3 * (y + 1) * tw), 3 * ((y + oy) * w + ox));
  return toImage(out, w, h);
}

/** Digits on an even background: all in the same scale, each in the middle of its image. */
function cutDigits(p: Picture, f: Found, ground: number[], w: number, h: number): Image565[] {
  const digits = f.boxes.slice(0, 10);
  const ch = Math.max(Math.max(...digits.map((b) => b[3] - b[1])) / FILL_H, ((Math.max(...digits.map((b) => b[2] - b[0])) / FILL_W) * h) / w);
  const cw = (ch * w) / h;
  const row = (r: number) => f.boxes.slice(r * f.cols, (r + 1) * f.cols);
  const rowTop = (r: number) => Math.min(...row(r).map((b) => b[1]));
  const rowEnd = (r: number) => Math.max(...row(r).map((b) => b[3]));
  return f.boxes.map(([x0, y0, x1, y1], i) => {
    const [c, r] = [i % f.cols, Math.floor(i / f.cols)];
    // the part of the picture that belongs to this digit: half way to its neighbours
    const left = c ? (f.boxes[i - 1][2] + x0) / 2 : 0;
    let right = c + 1 < f.cols && i + 1 < f.boxes.length ? (f.boxes[i + 1][0] + x1) / 2 : p.w;
    if (i === f.boxes.length - 1 && c && c + 1 < f.cols) right = Math.min(p.w, x1 + (x0 - left)); // the empty place may hold something
    const upper = r ? (rowEnd(r - 1) + rowTop(r)) / 2 : 0;
    const lower = r + 1 < f.rows ? (rowEnd(r) + rowTop(r + 1)) / 2 : p.h;
    const [bx, by] = [(x0 + x1 - cw) / 2, (y0 + y1 - ch) / 2];
    const rgb = resample(p, [bx, by, bx + cw, by + ch], w, h);
    // the background here may differ a little from the rest of the picture
    const close: number[][] = [[], [], []];
    for (let j = 0; j < rgb.length; j += 3) {
      if (Math.abs(rgb[j] - ground[0]) + Math.abs(rgb[j + 1] - ground[1]) + Math.abs(rgb[j + 2] - ground[2]) >= NEAR) continue;
      for (let k = 0; k < 3; k++) close[k].push(rgb[j + k]);
    }
    const shift = close[0].length > 0.1 * w * h ? close.map((v, k) => ground[k] - middle(v)) : [0, 0, 0];
    const soft = Math.max(1, 0.04 * cw);
    for (let y = 0; y < h; y++) {
      const sy = by + ((y + 0.5) * ch) / h;
      const my = Math.min(1, Math.max(0, Math.min(sy - upper, lower - sy) / soft));
      for (let x = 0; x < w; x++) {
        const sx = bx + ((x + 0.5) * cw) / w;
        const m = my * Math.min(1, Math.max(0, Math.min(sx - left, right - sx) / soft));
        for (let k = 0; k < 3; k++) {
          const o = 3 * (y * w + x) + k;
          rgb[o] = ground[k] + (rgb[o] + shift[k] - ground[k]) * m;
        }
      }
    }
    return toImage(rgb, w, h);
  });
}

/** What an image shows on top of the blank tube. */
interface Ink {
  on: Uint8Array;
  contrast: Uint16Array;
  top: number; // contrast of the strongest pixels
}

function inkOf(img: Image565, blank: Uint8ClampedArray): Ink {
  const a = rgb565ToRgba(img.px);
  const c = new Uint16Array(img.px.length);
  for (let i = 0; i < c.length; i++) for (let k = 0; k < 3; k++) c[i] += Math.abs(a[4 * i + k] - blank[4 * i + k]);
  const top = c.slice().sort()[Math.floor(0.985 * c.length)];
  const level = Math.max(24, 0.4 * top);
  return { on: Uint8Array.from(c, (v) => (v >= level ? 1 : 0)), contrast: c, top };
}

/** How well the ink fits each digit: log-likelihood against the best one, 0 and below. */
function rate({ on }: Ink, w: number, h: number): number[] {
  const cx = new Uint32Array(w);
  const cy = new Uint32Array(h);
  for (let i = 0; i < on.length; i++) {
    cx[i % w] += on[i];
    cy[(i / w) | 0] += on[i];
  }
  const xs = spans(cx, 1, 1);
  const ys = spans(cy, 1, 1);
  if (!xs.length || !ys.length) return Array(10).fill(0);
  const [y0, y1] = [ys[0][0], ys[ys.length - 1][1]];
  const [l, r] = [xs[0][0], xs[xs.length - 1][1]];
  const bw = Math.max(r - l, 0.55 * (y1 - y0)); // a 1 stays narrow
  const x0 = (l + r - bw) / 2;
  const sum = Array(10).fill(0);
  for (let v = 0; v < GRID_H; v++) {
    for (let u = 0; u < GRID_W; u++) {
      const xa = Math.floor(x0 + (u * bw) / GRID_W);
      const xb = Math.max(xa + 1, Math.floor(x0 + ((u + 1) * bw) / GRID_W));
      const ya = Math.floor(y0 + (v * (y1 - y0)) / GRID_H);
      const yb = Math.max(ya + 1, Math.floor(y0 + ((v + 1) * (y1 - y0)) / GRID_H));
      let ink = 0;
      for (let y = ya; y < yb; y++) for (let x = Math.max(0, xa); x < Math.min(w, xb); x++) ink += on[y * w + x];
      ink /= (xb - xa) * (yb - ya);
      for (let d = 0; d < 10; d++) {
        const q = Number(SHAPES[d][v * GRID_W + u]) / 9;
        sum[d] += ink * Math.log(q) + (1 - ink) * Math.log(1 - q);
      }
    }
  }
  const best = Math.max(...sum);
  return sum.map((s) => Math.max(-3, 0.9 * (s - best)));
}

/** Two separate dots of about the same size above each other. */
function isColon({ on }: Ink, w: number, h: number): boolean {
  const cy = new Uint32Array(h);
  for (let i = 0; i < on.length; i++) cy[(i / w) | 0] += on[i];
  const dots = spans(cy, 1, 3);
  if (dots.length !== 2) return false;
  const [a, b] = dots.map(([s, e]) => e - s);
  return Math.min(a, b) > 0.6 * Math.max(a, b) && dots[1][0] - dots[0][1] > 0.3 * a;
}

/** Digit of each of the ten images, which stand in rows of `cols`. */
export function orderDigits(scores: number[][], cols: number): { digits: number[]; sure: boolean } {
  const places = [...Array(10).keys()];
  const fits = (digits: number[]) => digits.reduce((s, d, i) => s + scores[i][d], 0);
  const orders: [number[], number][] = [
    [places, 0],
    [places.map((i) => (i + 1) % 10), 0],
    [places.map((i) => 9 - i), UNUSUAL],
    [places.map((i) => (10 - i) % 10), UNUSUAL], // 0 9 8 ... 1
  ];
  if (cols > 1 && cols < 10) {
    // the digits run down the columns
    const byColumn = places.slice().sort((a, b) => (a % cols) - (b % cols) || a - b);
    const down = places.map((i) => byColumn.indexOf(i));
    orders.push([down, UNUSUAL], [down.map((d) => (d + 1) % 10), UNUSUAL]);
  }
  const rated = orders.map(([digits, off]) => ({ digits, fit: fits(digits) - off })).sort((a, b) => b.fit - a.fit);
  return { digits: rated[0].digits, sure: rated[0].fit - rated[1].fit > 3 };
}

/** Cut a picture with all ten digits into images of w x h; further places: colon, blank, AM, PM. */
export function cutSheet(p: Picture, w: number, h: number): Sheet {
  const ground = borderColour(p);
  const contrast = new Uint16Array(p.w * p.h);
  for (let i = 0; i < contrast.length; i++) for (let k = 0; k < 3; k++) contrast[i] += Math.abs(p.rgba[4 * i + k] - ground[k]);
  const top = contrast.slice().sort()[Math.floor(0.99 * contrast.length)];
  if (top < 60) throw new SheetError('No digits found: too little contrast to the background.');
  const mask = (level: number) => Uint8Array.from(contrast, (c) => (c > level ? 1 : 0));
  const strokes = mask(CONTRAST * top);
  // images with a gap between them differ from the gap only a little, if their background is dark
  const faint = mask(12);
  let cols: number;
  let rows: number;
  let cells: Image565[];
  const frames = findDigits(faint, p.w, p.h);
  const glued = grids(p.w, p.h).find((g) => g.off < 0.012 && isGlued(strokes, p.w, p.h, g.cols, g.rows));
  const found = glued ? undefined : findDigits(strokes, p.w, p.h);
  if (frames && areFrames(frames, faint, p.w)) {
    ({ cols, rows } = frames);
    cells = frames.boxes.map((b) => cutTile(p, b, w, h));
  } else if (found) {
    ({ cols, rows } = found);
    cells = cutDigits(p, found, ground, w, h);
  } else {
    const grid = glued ?? findGrid(p);
    // on an even background the seams would cut through something: no grid
    const cuts = grid && edgeInk(strokes, p.w, p.h) < 0.01 && seamInk(strokes, p.w, p.h, grid.cols, grid.rows) > 0.05;
    if (!grid || cuts) throw new SheetError('Cannot tell ten digits apart in this picture. They need a gap between them and an even background, or an even grid.');
    ({ cols, rows } = grid);
    cells = gridBoxes(p.w, p.h, cols, rows).map((b) => cutTile(p, b, w, h));
  }

  const blank = rgb565ToRgba(makeBlank(cells).px);
  const inks = cells.map((c) => inkOf(c, blank));
  const strong = middle(inks.map((i) => i.top));
  // counted, as a thin 1 covers less than the share of pixels behind `top`
  const isEmpty = (i: number) => inks[i].contrast.reduce((n, c) => n + (c > Math.max(24, 0.3 * strong) ? 1 : 0), 0) < 0.002 * w * h;
  const filled = cells.map((_, i) => i).filter((i) => !isEmpty(i));
  if (filled.length < 10) throw new SheetError(`Only ${filled.length} digits found in this picture.`);
  const { digits, sure } = orderDigits(filled.slice(0, 10).map((i) => rate(inks[i], w, h)), cols);
  const images = new Map<number, Image565>();
  digits.forEach((d, i) => images.set(0x30 + d, cells[filled[i]]));
  const empty = cells.findIndex((_, i) => isEmpty(i));
  if (empty >= 0) images.set(CODE_BLANK, cells[empty]);
  const rest = filled.slice(10);
  const colon = rest.findIndex((i) => isColon(inks[i], w, h));
  if (colon >= 0) images.set(CODE_COLON, cells[rest.splice(colon, 1)[0]]);
  if (rest.length === 2) {
    images.set(CODE_AM, cells[rest[0]]);
    images.set(CODE_PM, cells[rest[1]]);
  }
  return { images, cols, rows, sure };
}
