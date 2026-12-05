// SPDX-License-Identifier: GPL-3.0-or-later
// ETF encoder/decoder tests: the shared fixtures of the C and Python implementations
// (test/host/fixtures) and pixel parity with faces encoded by Python (P4.7).
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import { Inflate as PakoInflate } from 'pako';
import {
  buildFace,
  crc32,
  DEFLATE_WBITS,
  DEFLATE565,
  DEFLATE_PAL8,
  decodeGlyph,
  encodeGlyph,
  type Face,
  type Image565,
  glyphCodeForFile,
  readFace,
  renderCanvas,
  rgb565ToRgba,
  rgbaTo565,
  type Inflate,
  writeFace,
} from './etf.ts';

/**
 * Strict raw inflate like the firmware and etf._inflate: distances above 4096, data after the end
 * of the stream and a missing end are errors.
 */
const strictInflate: Inflate = (data, expect) => {
  const inf = new PakoInflate({ raw: true, windowBits: DEFLATE_WBITS, chunkSize: Math.max(expect, 1024) + 1 });
  const chunks: Uint8Array[] = [];
  inf.onData = (c) => {
    chunks.push(c as Uint8Array);
  };
  inf.push(data, true);
  if (inf.err) throw new Error(inf.msg || `error ${inf.err}`);
  const state = inf as unknown as { ended: boolean; strm: { avail_in: number } };
  if (!state.ended || state.strm.avail_in > 0) throw new Error('stream incomplete or trailing data');
  const total = chunks.reduce((n, c) => n + c.length, 0);
  const out = new Uint8Array(total);
  let pos = 0;
  for (const c of chunks) {
    out.set(c, pos);
    pos += c.length;
  }
  return out;
};

const FIXTURES = new URL('../../test/host/fixtures/', import.meta.url);
const fixture = (name: string) => new Uint8Array(readFileSync(new URL(name, FIXTURES)));

/** Full-canvas pixels of every glyph in table order, big-endian (the .expect format). */
function canvases(face: Face): Uint8Array {
  const n = face.canvasW * face.canvasH;
  const out = new Uint8Array(face.glyphs.length * n * 2);
  face.glyphs.forEach((g, i) => {
    renderCanvas(face, g).forEach((v, k) => {
      out[2 * (i * n + k)] = v >> 8;
      out[2 * (i * n + k) + 1] = v & 0xff;
    });
  });
  return out;
}

function outcome(buf: Uint8Array): string {
  try {
    readFace(buf, { verifyCrc: false });
  } catch {
    return 'open_error';
  }
  try {
    readFace(buf);
  } catch {
    return 'crc_error';
  }
  try {
    readFace(buf, { inflate: strictInflate });
  } catch {
    return 'decode_error';
  }
  return 'ok';
}

/** Deterministic pseudo-random numbers (xorshift32). */
function rng(seed: number) {
  let s = seed >>> 0 || 1;
  return () => {
    s ^= s << 13;
    s >>>= 0;
    s ^= s >>> 17;
    s ^= s << 5;
    s >>>= 0;
    return s;
  };
}

function image(w: number, h: number, fn: (x: number, y: number) => number): Image565 {
  const px = new Uint16Array(w * h);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) px[y * w + x] = fn(x, y) & 0xffff;
  return { w, h, px };
}

test('crc32 is the zlib CRC', () => {
  assert.equal(crc32(new TextEncoder().encode('123456789')), 0xcbf43926);
  const a = new TextEncoder().encode('1234');
  const b = new TextEncoder().encode('56789');
  assert.equal(crc32(b, crc32(a)), 0xcbf43926);
});

test('shared fixtures give the expected outcome and pixels', () => {
  const manifest = new TextDecoder().decode(fixture('manifest.txt')).trim().split('\n');
  assert.ok(manifest.length > 20);
  for (const line of manifest) {
    const [name, expected] = line.trim().split(/\s+/);
    const buf = fixture(`${name}.etf`);
    assert.equal(outcome(buf), expected, name);
    if (expected === 'ok') {
      const face = readFace(buf, { inflate: strictInflate });
      assert.deepEqual(canvases(face), fixture(`${name}.expect`), name);
    }
  }
});

test('JS-encoded faces decode to the same canvases as the Python-encoded fixtures', () => {
  for (const name of ['raw565', 'rle565', 'pal8_rle', 'deflate565', 'deflate_pal8', 'auto_cropped']) {
    const py = readFace(fixture(`${name}.etf`), { inflate: strictInflate });
    const images = new Map<number, Image565>();
    for (const g of py.glyphs) images.set(g.code, { w: py.canvasW, h: py.canvasH, px: renderCanvas(py, g) });
    const js = readFace(writeFace(buildFace(images, py.meta)), { inflate: strictInflate });
    assert.deepEqual(js.meta, py.meta, name);
    assert.deepEqual(canvases(js), canvases(py), name);
  }
});

test('every encoding round-trips, DEFLATE keeps distances within 4096 bytes', () => {
  const next = rng(7);
  const palette = [0x0000, 0xf800, 0x07e0, 0x001f, 0xffff, 0x8410];
  const images = [
    image(135, 240, (x, y) => ((x * 7) ^ (y * 13)) * 97), // gradient-like, many colours
    image(135, 240, (x, y) => palette[((x >> 3) + (y >> 4)) % palette.length]), // few colours
    image(135, 240, (x, y) => (y % 20 === 0 && x < 100 ? 0xffff : (x * y) % 6 === 0 ? 0x1234 : 0)),
    image(135, 240, () => next()), // noise: DEFLATE gains nothing
    image(140, 3, (x) => (x < 130 ? 0x1111 : 0xf81f)), // rows wider than one RLE packet
    image(1, 1, () => 0xabcd),
  ];
  // repeating every 20 rows = 5400 bytes: a full zlib window would reference further back
  images.push(image(135, 240, (x, y) => (y % 20) * 1000 + x * 31));
  for (const img of images) {
    const variants = encodeGlyph(img);
    for (const [enc, data] of variants) {
      const g = { code: 0x30, x: 0, y: 0, w: img.w, h: img.h, encoding: enc, flags: 0, keyColor: 0, bgColor: 0, data };
      assert.deepEqual(decodeGlyph(g, strictInflate), img.px, `encoding ${enc}`);
    }
    assert.ok(variants.has(DEFLATE565));
  }
  assert.ok(encodeGlyph(images[1]).has(DEFLATE_PAL8));
  assert.ok(!encodeGlyph(images[3]).has(DEFLATE_PAL8)); // > 256 colours
});

test('buildFace crops borders and writes a valid face', () => {
  const images = new Map<number, Image565>();
  for (let d = 0; d < 10; d++) {
    images.set(0x30 + d, image(80, 160, (x, y) => (x >= 20 + d && x < 50 && y >= 40 && y < 120 ? 0xf800 + d : 0x0841)));
  }
  images.set(0x20, image(80, 160, () => 0x0841)); // blank: crops to 1x1
  const data = writeFace(buildFace(images, { name: 'Test', license: 'CC0-1.0' }));
  const face = readFace(data, { inflate: strictInflate });
  assert.equal(face.glyphs.length, 11);
  assert.deepEqual(face.meta, { name: 'Test', license: 'CC0-1.0' });
  const seven = face.glyphs.find((g) => g.code === 0x37)!;
  assert.deepEqual([seven.x, seven.y, seven.w, seven.h, seven.bgColor], [27, 40, 23, 80, 0x0841]);
  const blank = face.glyphs.find((g) => g.code === 0x20)!;
  assert.deepEqual([blank.w, blank.h], [1, 1]);
  for (const g of face.glyphs) assert.deepEqual(renderCanvas(face, g), images.get(g.code)!.px);
  assert.throws(() => buildFace(new Map([[0x30, images.get(0x30)!]]), {}), /missing digit 1/);
});

test('colour conversion rounds like the Python encoder', () => {
  const rgba = new Uint8Array([255, 255, 255, 255, 0, 0, 0, 255, 8, 4, 8, 255, 4, 2, 3, 0]);
  const img = rgbaTo565(rgba, 4, 1);
  // (v * 31 + 127) // 255 etc.
  assert.deepEqual([...img.px], [0xffff, 0x0000, (1 << 11) | (1 << 5) | 1, 0]);
  assert.deepEqual([...rgb565ToRgba(new Uint16Array([0xffff]))], [255, 255, 255, 255]);
});

test('glyph codes from file names', () => {
  assert.equal(glyphCodeForFile('7.png'), 0x37);
  assert.equal(glyphCodeForFile('Colon.PNG'), 0x3a);
  assert.equal(glyphCodeForFile('blank.bmp'), 0x20);
  assert.equal(glyphCodeForFile('13.bmp'), 0x33); // numbered sets: the last digit counts
  assert.equal(glyphCodeForFile('digit_9.jpg'), 0x39);
  assert.equal(glyphCodeForFile('logo.png'), undefined);
});
