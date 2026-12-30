// SPDX-License-Identifier: GPL-3.0-or-later
// Colon, AM / PM and blank tube made from the digits of an image set (P8.3).
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { type Image565, rgb565ToRgba, rgbaTo565 } from './etf.ts';
import { addMissingSigns, CODE_AM, CODE_BLANK, CODE_COLON, CODE_PM, makeSigns } from './signs.ts';

const W = 80;
const H = 160;
type Rgb = [number, number, number];

function image(color: (x: number, y: number) => Rgb): Image565 {
  const a = new Uint8Array(W * H * 4);
  for (let i = 0; i < W * H; i++) a.set([...color(i % W, Math.floor(i / W)), 255], 4 * i);
  return rgbaTo565(a, W, H);
}

/** Ten "digits": a vertical bar 8 px wide at different places, with a linear glow of 12 px. */
function bars(ink: Rgb, glow: Rgb, bg: Rgb): Map<number, Image565> {
  const m = new Map<number, Image565>();
  for (let d = 0; d < 10; d++) {
    const cx = 13 + 6 * d;
    m.set(0x30 + d, image((x, y) => {
      const r = Math.max(Math.abs(x + 0.5 - cx) - 4, Math.abs(y + 0.5 - 80) - 60);
      if (r <= 0) return ink;
      const f = Math.max(0, 1 - r / 12);
      return [0, 1, 2].map((k) => bg[k] + (glow[k] - bg[k]) * f) as Rgb;
    }));
  }
  return m;
}

const at = (img: Image565, x: number, y: number) => [...rgb565ToRgba(img.px).slice(4 * (y * W + x), 4 * (y * W + x) + 3)];
const near = (a: number[], b: number[], tolerance: number) => a.every((v, k) => Math.abs(v - b[k]) <= tolerance);

test('the colon has the core, the glow and the background of the digits', () => {
  const m = bars([255, 240, 180], [200, 30, 0], [0, 0, 0]);
  assert.deepEqual(addMissingSigns(m), [CODE_BLANK, CODE_COLON, CODE_AM, CODE_PM]);
  const c = m.get(CODE_COLON)!;
  const y = Math.round(20 + 0.32 * 119);
  assert.ok(near(at(c, 40, y), [255, 240, 180], 12), `core ${at(c, 40, y)}`);
  const [r, g, b] = at(c, 40 + 9, y);
  assert.ok(r > 60 && r > 3 * g && b < 20, `glow ${[r, g, b]}`);
  assert.deepEqual(at(c, 2, 2), [0, 0, 0]);
  assert.ok(near(at(c, 40, 80), [0, 0, 0], 12), 'nothing between the dots');
});

test('AM and PM differ in the first letter only and stay inside the panel', () => {
  const m = bars([255, 240, 180], [200, 30, 0], [0, 0, 0]);
  addMissingSigns(m);
  const [am, pm] = [m.get(CODE_AM)!, m.get(CODE_PM)!];
  let [left, right, core] = [0, 0, 0];
  for (let i = 0; i < W * H; i++) {
    const x = i % W;
    if (am.px[i] !== pm.px[i]) x < W / 2 ? left++ : right++;
    const bright = at(am, x, Math.floor(i / W))[1] > 200;
    if (bright) core++;
    assert.ok(!bright || (x >= 10 && x < W - 10), `stroke at x = ${x}`);
  }
  assert.ok(left > 50 && right < left / 4, `${left} ${right}`);
  assert.ok(core > 150, `core ${core}`);
});

test('dark digits on a light background', () => {
  const m = bars([20, 20, 20], [230, 230, 220], [230, 230, 220]);
  addMissingSigns(m);
  assert.ok(near(at(m.get(CODE_COLON)!, 40, 58), [20, 20, 20], 12));
  assert.ok(near(at(m.get(CODE_BLANK)!, 40, 80), [230, 230, 220], 8));
});

test('digits in different colours: the colon has one of them, not the mean', () => {
  const m = bars([255, 0, 0], [0, 0, 0], [0, 0, 0]);
  const blue = bars([0, 0, 255], [0, 0, 0], [0, 0, 0]);
  for (let d = 0; d < 10; d += 2) m.set(0x30 + d, blue.get(0x30 + d)!);
  addMissingSigns(m);
  const [r, g, b] = at(m.get(CODE_COLON)!, 40, 58);
  assert.ok(Math.max(r, b) > 240 && Math.min(r, b) < 10 && g < 10, `${[r, g, b]}`);
});

test('a spot all digits cover does not stay in the blank tube, a logo does', () => {
  const colors: Rgb[] = [[210, 20, 20], [0, 70, 120], [250, 180, 40], [100, 200, 210], [130, 50, 140]];
  const logo = (x: number, y: number) => x >= 36 && x < 44 && y >= 148 && y < 152;
  const m = new Map<number, Image565>();
  for (let d = 0; d < 10; d++) {
    // blocks of 16 px: the top row in every digit, below it one column; every block in its own colour
    m.set(0x30 + d, image((x, y) => {
      if (logo(x, y)) return [200, 200, 200];
      const [u, v] = [Math.floor(x / 16), Math.floor(y / 16)];
      const on = (v === 2 && u >= 1 && u <= 3) || (v > 2 && v < 8 && u === 1 + (d % 3));
      return on ? colors[(u + 2 * v + d) % 5] : [0, 0, 0];
    }));
  }
  addMissingSigns(m);
  const blank = m.get(CODE_BLANK)!;
  for (let i = 0; i < W * H; i++) {
    const [x, y] = [i % W, Math.floor(i / W)];
    assert.ok(near(at(blank, x, y), logo(x, y) ? [200, 200, 200] : [0, 0, 0], 8), `${x} ${y}: ${at(blank, x, y)}`);
  }
  // the dark blocks are no glow: right beside the sign is the background
  const colon = m.get(CODE_COLON)!;
  const lit = [...Array(W * H).keys()].filter((i) => !logo(i % W, Math.floor(i / W)) && !near(at(colon, i % W, Math.floor(i / W)), [0, 0, 0], 24));
  assert.ok(lit.length > 0);
  const dim = lit.filter((i) => Math.max(...at(colon, i % W, Math.floor(i / W))) < 100);
  assert.ok(dim.length < lit.length / 4, `${dim.length} of ${lit.length}`);
  const core = lit.map((i) => at(colon, i % W, Math.floor(i / W))).filter((c) => colors.some((k) => near(c, k, 12)));
  assert.ok(core.length > lit.length / 2, `${core.length} of ${lit.length} in a colour of the blocks`);
});

test('unlit segments stay in the blank tube', () => {
  const m = new Map<number, Image565>();
  for (let d = 0; d < 10; d++) {
    m.set(0x30 + d, image((x, y) => (y < 20 || y >= 140 || x % 20 < 8 ? [0, 0, 0] : Math.floor(x / 20) === d % 4 ? [255, 0, 0] : [50, 0, 0])));
  }
  addMissingSigns(m);
  assert.ok(near(at(m.get(CODE_BLANK)!, 12, 80), [50, 0, 0], 8));
});

test('pictures of the set are kept', () => {
  const m = bars([255, 0, 0], [0, 0, 0], [0, 0, 0]);
  const blank = image(() => [0, 0, 80]);
  m.set(CODE_BLANK, blank);
  assert.deepEqual(addMissingSigns(m), [CODE_COLON, CODE_AM, CODE_PM]);
  assert.equal(m.get(CODE_BLANK), blank);
  assert.deepEqual(at(m.get(CODE_COLON)!, 2, 2), at(blank, 2, 2));
  const own = m.get(CODE_COLON);
  assert.deepEqual(addMissingSigns(m), []);
  assert.equal(m.get(CODE_COLON), own);
});

test('no signs without digits or strokes', () => {
  const m = bars([255, 0, 0], [0, 0, 0], [0, 0, 0]);
  m.delete(0x37);
  assert.deepEqual(addMissingSigns(m), []);
  const flat = image(() => [9, 9, 9]);
  assert.equal(makeSigns(Array(10).fill(flat), flat), undefined);
});
