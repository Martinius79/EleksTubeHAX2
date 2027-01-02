// SPDX-License-Identifier: GPL-3.0-or-later
// One picture with all digits cut into the images of a face (P8.21).
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { type Image565, rgb565ToRgba } from './etf.ts';
import { cutSheet, orderDigits, type Picture, SheetError } from './sheet.ts';
import { CODE_BLANK, CODE_COLON } from './signs.ts';

const W = 80;
const H = 160;
type Rgb = [number, number, number];

// segments a-g as x0, y0, x1, y1 in a box of 40 x 100
const SEGMENTS = [[0, 0, 40, 10], [30, 0, 40, 50], [30, 50, 40, 100], [0, 90, 40, 100], [0, 50, 10, 100], [0, 0, 10, 50], [0, 45, 40, 55]];
const DIGITS = ['abcdef', 'bc', 'abged', 'abgcd', 'fgbc', 'afgcd', 'afgcde', 'abc', 'abcdefg', 'abcdfg'];

/** Is the point of the box ink? `d` = 10: colon. */
function ink(d: number, x: number, y: number): boolean {
  if (d === 10) return x >= 15 && x < 25 && ((y >= 25 && y < 35) || (y >= 65 && y < 75));
  return [...(DIGITS[d] ?? '')].some((c) => {
    const [x0, y0, x1, y1] = SEGMENTS[c.charCodeAt(0) - 97];
    return x >= x0 && x < x1 && y >= y0 && y < y1;
  });
}

/** Places of cw x ch in `cols` columns with `gap` around them; digits from (ox, oy) in their place. */
function sheet(chars: number[], cols: number, cw: number, ch: number, ground: (x: number, y: number) => Rgb, offset: (i: number) => [number, number], gap = 0): Picture {
  const rows = Math.ceil(chars.length / cols);
  const w = cols * cw + (cols + 1) * gap;
  const h = rows * ch + (rows + 1) * gap;
  const rgba = new Uint8ClampedArray(w * h * 4).fill(255);
  chars.forEach((d, i) => {
    const [ox, oy] = offset(i);
    for (let y = 0; y < ch; y++) {
      for (let x = 0; x < cw; x++) {
        const o = 4 * ((gap + Math.floor(i / cols) * (ch + gap) + y) * w + gap + (i % cols) * (cw + gap) + x);
        rgba.set(ink(d, x - ox, y - oy) ? [255, 200, 90] : ground(x, y), o);
      }
    }
  });
  return { rgba, w, h };
}

const black = (): Rgb => [0, 0, 0];
const ten = [...Array(10).keys()];

/** The digit an image shows, from the middles of its segments in the box of its ink. */
function shown(img: Image565): number {
  const a = rgb565ToRgba(img.px);
  const on = (x: number, y: number) => a[4 * (Math.round(y) * img.w + Math.round(x))] > 200;
  let [x0, x1, y0, y1] = [img.w, 0, img.h, 0];
  for (let y = 0; y < img.h; y++) {
    for (let x = 0; x < img.w; x++) {
      if (on(x, y)) [x0, x1, y0, y1] = [Math.min(x0, x), Math.max(x1, x), Math.min(y0, y), Math.max(y1, y)];
    }
  }
  const s = (y1 - y0 + 1) / 100;
  if (x1 - x0 < 20 * s) return 1;
  const lit = SEGMENTS.map(([l, t, r, b], k) => (on(x0 + ((l + r) / 2) * s, y0 + ((t + b) / 2) * s) ? String.fromCharCode(97 + k) : '')).join('');
  return DIGITS.findIndex((d) => [...d].sort().join('') === lit);
}

const assertDigits = (images: Map<number, Image565>) => assert.deepEqual(ten.map((d) => shown(images.get(0x30 + d)!)), ten);

test('digits on an even background, not in an exact grid, with a colon and an empty place', () => {
  const p = sheet([...ten, 10, 11], 6, 90, 150, () => [10, 20, 60], (i) => [18 + ((i * 7) % 11), 20 + (i > 5 ? 9 : 0) + (i % 3)]);
  const s = cutSheet(p, W, H);
  assert.deepEqual([s.cols, s.rows, s.sure], [6, 2, true]);
  assertDigits(s.images);
  assert.ok(s.images.has(CODE_COLON));
  const a = rgb565ToRgba(s.images.get(0x31)!.px);
  // the narrow 1 is in the middle and the background goes up to the edge
  assert.ok(a[4 * (80 * W + 40)] > 200);
  assert.deepEqual([...a.slice(0, 3)], [8, 20, 57]);
});

test('a line that starts with 1 and ends with 0', () => {
  const s = cutSheet(sheet([1, 2, 3, 4, 5, 6, 7, 8, 9, 0], 10, 70, 140, black, (i) => [12 + (i % 4), 20]), W, H);
  assert.deepEqual([s.cols, s.rows], [10, 1]);
  assertDigits(s.images);
});

test('glued images with a picture behind the digits keep the place of the digits', () => {
  const picture = (x: number, y: number): Rgb => [40 + ((x * 3) % 60), 30 + ((y * 2) % 90), 20 + (((x + y) * 5) % 70)];
  const s = cutSheet(sheet(ten, 5, W, H, picture, () => [25, 30]), W, H);
  assert.deepEqual([s.cols, s.rows], [5, 2]);
  assertDigits(s.images);
  const a = rgb565ToRgba(s.images.get(0x31)!.px);
  assert.ok(a[4 * (60 * W + 60)] > 200); // right edge of the box, not centred
});

test('glued images with an empty tube and a colon', () => {
  const s = cutSheet(sheet([...ten, 10, 11], 4, W, H, black, () => [20, 30]), W, H);
  assert.deepEqual([s.cols, s.rows], [4, 3]);
  assertDigits(s.images);
  assert.ok(s.images.has(CODE_COLON) && s.images.has(CODE_BLANK));
});

test('images with a gap between them are cut at the gap', () => {
  const p = sheet(ten, 5, W, H, () => [0, 0, 40], () => [20, 30], 6);
  const s = cutSheet(p, W, H);
  assertDigits(s.images);
  assert.deepEqual([...rgb565ToRgba(s.images.get(0x38)!.px).slice(0, 3)], [0, 0, 41]);
});

test('pictures without ten digits are refused', () => {
  assert.throws(() => cutSheet(sheet([11], 1, 300, 200, black, () => [0, 0]), W, H), SheetError);
  assert.throws(() => cutSheet(sheet([1, 2, 3], 3, 90, 150, black, () => [20, 20]), W, H), SheetError);
});

test('an unusual order needs to fit clearly better', () => {
  const scores = (digits: number[], off: number) => digits.map((d) => ten.map((k) => (k === d ? 0 : -off)));
  const down = ten.slice().reverse();
  assert.deepEqual(orderDigits(scores(down, 3), 10), { digits: down, sure: true });
  const weak = orderDigits(scores(down, 0.1), 10);
  assert.notDeepEqual(weak.digits, down);
  assert.equal(weak.sure, false);
  const columns = [0, 5, 1, 6, 2, 7, 3, 8, 4, 9];
  assert.deepEqual(orderDigits(scores(columns, 3), 2).digits, columns);
});
