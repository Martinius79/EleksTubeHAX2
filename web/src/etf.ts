// SPDX-License-Identifier: GPL-3.0-or-later
// ETF clock-face encoder and decoder (docs/FORMAT_ETF.md v1.0), a port of tools/etf/etf.py.
// Pixels are RGB565 values in a Uint16Array, row by row. Byte-identical output to Python is not
// possible (DEFLATE streams differ between implementations); decoded pixels are identical.

// deflate half of pako only (the package entry point bundles inflate too)
import { deflateRaw } from 'pako/lib/deflate.js';

export const RAW565 = 0;
export const RLE565 = 1;
export const PAL8_RLE = 2;
export const DEFLATE565 = 3;
export const DEFLATE_PAL8 = 4;
export const ENC_NAMES = ['RAW565', 'RLE565', 'PAL8_RLE', 'DEFLATE565', 'DEFLATE_PAL8'];

const MAGIC = [0x45, 0x54, 0x46, 0x1a];
const HEADER_SIZE = 32;
const ENTRY_SIZE = 32;
const MAX_META = 4096;
export const DEFLATE_WBITS = 12; // max match distance 4096 bytes (spec 5.4)

/** Glyph names of image files (as in etf.py) -> glyph code. */
export const GLYPH_NAMES: Record<string, number> = {
  ...Object.fromEntries([...Array(10).keys()].map((d) => [String(d), 0x30 + d])),
  blank: 0x20,
  colon: 0x3a,
  minus: 0x2d,
  dot: 0x2e,
  am: 0xe000,
  pm: 0xe001,
};

export class EtfError extends Error {
  readonly kind: 'open' | 'crc' | 'decode';
  constructor(message: string, kind: 'open' | 'crc' | 'decode') {
    super(message);
    this.kind = kind;
  }
}

export interface Image565 {
  w: number;
  h: number;
  px: Uint16Array; // w*h RGB565 values, row by row
}

export interface Glyph {
  code: number;
  x: number;
  y: number;
  w: number;
  h: number;
  encoding: number;
  flags: number;
  keyColor: number;
  bgColor: number;
  data: Uint8Array;
  pixels?: Uint16Array; // decoded (reader only)
}

export interface Face {
  canvasW: number;
  canvasH: number;
  glyphs: Glyph[];
  meta: Record<string, string>;
}

// --- helpers ---------------------------------------------------------------------------------

const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();

/** zlib CRC32, continuing from `crc` like zlib.crc32(data, crc). */
export function crc32(data: Uint8Array, crc = 0): number {
  let c = ~crc >>> 0;
  for (let i = 0; i < data.length; i++) c = CRC_TABLE[(c ^ data[i]) & 0xff] ^ (c >>> 8);
  return ~c >>> 0;
}

/** RGBA bytes (canvas ImageData) -> RGB565, rounded like etf.rgb_to_565. Alpha is ignored. */
export function rgbaTo565(rgba: Uint8ClampedArray | Uint8Array, w: number, h: number): Image565 {
  const px = new Uint16Array(w * h);
  for (let i = 0; i < w * h; i++) {
    const r = Math.floor((rgba[4 * i] * 31 + 127) / 255);
    const g = Math.floor((rgba[4 * i + 1] * 63 + 127) / 255);
    const b = Math.floor((rgba[4 * i + 2] * 31 + 127) / 255);
    px[i] = (r << 11) | (g << 5) | b;
  }
  return { w, h, px };
}

/** RGB565 -> RGBA bytes for a canvas (bit replication like etf.rgb565_to_rgb). */
export function rgb565ToRgba(px: Uint16Array): Uint8ClampedArray {
  const out = new Uint8ClampedArray(px.length * 4);
  for (let i = 0; i < px.length; i++) {
    const v = px[i];
    const r = (v >> 11) & 0x1f;
    const g = (v >> 5) & 0x3f;
    const b = v & 0x1f;
    out[4 * i] = (r << 3) | (r >> 2);
    out[4 * i + 1] = (g << 2) | (g >> 4);
    out[4 * i + 2] = (b << 3) | (b >> 2);
    out[4 * i + 3] = 255;
  }
  return out;
}

class Bytes {
  buf = new Uint8Array(1024);
  len = 0;
  private grow(n: number) {
    if (this.len + n <= this.buf.length) return;
    const next = new Uint8Array(Math.max(this.buf.length * 2, this.len + n));
    next.set(this.buf.subarray(0, this.len));
    this.buf = next;
  }
  u8(v: number) {
    this.grow(1);
    this.buf[this.len++] = v;
  }
  be16(v: number) {
    this.grow(2);
    this.buf[this.len++] = v >> 8;
    this.buf[this.len++] = v & 0xff;
  }
  bytes(b: Uint8Array) {
    this.grow(b.length);
    this.buf.set(b, this.len);
    this.len += b.length;
  }
  result(): Uint8Array {
    return this.buf.slice(0, this.len);
  }
}

function be16Bytes(values: ArrayLike<number>): Uint8Array {
  const out = new Uint8Array(values.length * 2);
  for (let i = 0; i < values.length; i++) {
    out[2 * i] = values[i] >> 8;
    out[2 * i + 1] = values[i] & 0xff;
  }
  return out;
}

// --- encoders --------------------------------------------------------------------------------

/** PackBits-style RLE like etf._rle_rows; packets never cross rows. psize 2 = RGB565, 1 = index. */
function rleRows(values: ArrayLike<number>, w: number, h: number, psize: 1 | 2): Uint8Array {
  const out = new Bytes();
  const put = (v: number) => (psize === 2 ? out.be16(v) : out.u8(v));
  for (let y = 0; y < h; y++) {
    const row = y * w;
    const lit: number[] = [];
    const flush = () => {
      for (let i = 0; i < lit.length; i += 128) {
        const chunk = lit.slice(i, i + 128);
        out.u8(chunk.length - 1);
        chunk.forEach(put);
      }
      lit.length = 0;
    };
    let i = 0;
    while (i < w) {
      let j = i;
      while (j + 1 < w && values[row + j + 1] === values[row + i] && j - i < 127) j++;
      const run = j - i + 1;
      if (run >= 2) {
        flush();
        out.u8(0x80 | (run - 1));
        put(values[row + i]);
        i = j + 1;
      } else {
        lit.push(values[row + i]);
        i++;
      }
    }
    flush();
  }
  return out.result();
}

function deflate(data: Uint8Array): Uint8Array {
  return deflateRaw(data, { level: 9, windowBits: DEFLATE_WBITS, memLevel: 9 });
}

/** Sorted distinct colours and the index image, or undefined for more than 256 colours. */
function palette(px: Uint16Array): { colours: number[]; idx: Uint8Array } | undefined {
  const set = new Set<number>();
  for (const v of px) {
    set.add(v);
    if (set.size > 256) return undefined;
  }
  const colours = [...set].sort((a, b) => a - b);
  const pos = new Map(colours.map((c, i) => [c, i]));
  const idx = new Uint8Array(px.length);
  for (let i = 0; i < px.length; i++) idx[i] = pos.get(px[i])!;
  return { colours, idx };
}

/** All applicable encodings of an image -> {encoding: data}, like etf.encode_glyph. */
export function encodeGlyph(img: Image565, only?: number): Map<number, Uint8Array> {
  const res = new Map<number, Uint8Array>();
  const want = (e: number) => only === undefined || only === e;
  const raw = be16Bytes(img.px);
  if (want(RAW565)) res.set(RAW565, raw);
  if (want(RLE565)) res.set(RLE565, rleRows(img.px, img.w, img.h, 2));
  if (want(DEFLATE565)) res.set(DEFLATE565, deflate(raw));
  const pal = want(PAL8_RLE) || want(DEFLATE_PAL8) ? palette(img.px) : undefined;
  if (pal) {
    const head = new Bytes();
    head.u8(pal.colours.length & 0xff);
    head.u8(pal.colours.length >> 8);
    head.bytes(be16Bytes(pal.colours));
    const h = head.result();
    const join = (body: Uint8Array) => {
      const out = new Uint8Array(h.length + body.length);
      out.set(h);
      out.set(body, h.length);
      return out;
    };
    if (want(PAL8_RLE)) res.set(PAL8_RLE, join(rleRows(pal.idx, img.w, img.h, 1)));
    if (want(DEFLATE_PAL8)) res.set(DEFLATE_PAL8, join(deflate(pal.idx)));
  }
  if (res.size === 0) throw new EtfError('encoding not applicable (>256 colours?)', 'decode');
  return res;
}

/** Most frequent corner colour (ties: the smallest value). */
export function cornerBg(img: Image565): number {
  const { w, h, px } = img;
  const corners = [px[0], px[w - 1], px[(h - 1) * w], px[h * w - 1]];
  let best = corners[0];
  let bestCount = 0;
  for (const c of corners) {
    const n = corners.filter((v) => v === c).length;
    if (n > bestCount || (n === bestCount && c < best)) {
      best = c;
      bestCount = n;
    }
  }
  return best;
}

/** Crop rows/columns that consist only of `bg` (at least 1x1 remains), like etf.crop_uniform. */
export function cropUniform(img: Image565, bg: number): { x: number; y: number; img: Image565 } {
  const { w, h, px } = img;
  let x0 = w;
  let x1 = -1;
  let y0 = h;
  let y1 = -1;
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      if (px[y * w + x] !== bg) {
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
      }
    }
  }
  if (x1 < 0) return { x: 0, y: 0, img: { w: 1, h: 1, px: px.slice(0, 1) } };
  const cw = x1 - x0 + 1;
  const ch = y1 - y0 + 1;
  const out = new Uint16Array(cw * ch);
  for (let y = 0; y < ch; y++) out.set(px.subarray((y0 + y) * w + x0, (y0 + y) * w + x1 + 1), y * cw);
  return { x: x0, y: y0, img: { w: cw, h: ch, px: out } };
}

export interface GlyphReport {
  code: number;
  w: number;
  h: number;
  encoding: number;
  sizes: Map<number, number>;
}

/**
 * Build a face from full-canvas images (glyph code -> image, all the same size), like
 * etf.build_face: crop uniform borders, choose the smallest encoding per glyph.
 */
export function buildFace(
  images: Map<number, Image565>,
  meta: Record<string, string>,
  report?: GlyphReport[],
): Face {
  for (let d = 0; d < 10; d++) {
    if (!images.has(0x30 + d)) throw new EtfError(`missing digit ${d}`, 'open');
  }
  let face: Face | undefined;
  for (const code of [...images.keys()].sort((a, b) => a - b)) {
    const full = images.get(code)!;
    if (!face) face = { canvasW: full.w, canvasH: full.h, glyphs: [], meta };
    else if (full.w !== face.canvasW || full.h !== face.canvasH)
      throw new EtfError(`glyph U+${code.toString(16)}: size differs`, 'open');
    const bg = cornerBg(full);
    const { x, y, img } = cropUniform(full, bg);
    const variants = encodeGlyph(img);
    let enc = -1;
    for (const [e, d] of variants) {
      if (enc < 0 || d.length < variants.get(enc)!.length) enc = e;
    }
    face.glyphs.push({
      code,
      x,
      y,
      w: img.w,
      h: img.h,
      encoding: enc,
      flags: 0,
      keyColor: 0,
      bgColor: bg,
      data: variants.get(enc)!,
    });
    report?.push({ code, w: img.w, h: img.h, encoding: enc, sizes: new Map([...variants].map(([e, d]) => [e, d.length])) });
  }
  return face!;
}

// --- container -------------------------------------------------------------------------------

const align4 = (n: number) => (n + 3) & ~3;

export function writeFace(face: Face): Uint8Array {
  const glyphs = [...face.glyphs].sort((a, b) => a.code - b.code);
  const meta = new TextEncoder().encode(
    Object.entries(face.meta)
      .map(([k, v]) => `${k}=${v}\n`)
      .join(''),
  );
  if (meta.length > MAX_META) throw new EtfError('metadata too large', 'open');
  const tableOff = HEADER_SIZE;
  const metaOff = tableOff + ENTRY_SIZE * glyphs.length;
  let pos = align4(metaOff + meta.length);
  const offsets: number[] = [];
  glyphs.forEach((g, i) => {
    offsets.push(pos);
    pos += g.data.length;
    if (i < glyphs.length - 1) pos = align4(pos);
  });
  const out = new Uint8Array(pos);
  const dv = new DataView(out.buffer);
  out.set(MAGIC, 0);
  out[4] = 1;
  out[5] = 0;
  dv.setUint16(6, HEADER_SIZE, true);
  dv.setUint16(8, face.canvasW, true);
  dv.setUint16(10, face.canvasH, true);
  dv.setUint16(12, glyphs.length, true);
  dv.setUint16(14, 0, true);
  dv.setUint32(16, tableOff, true);
  dv.setUint32(20, meta.length ? metaOff : 0, true);
  dv.setUint32(24, meta.length, true);
  glyphs.forEach((g, i) => {
    const e = tableOff + i * ENTRY_SIZE;
    dv.setUint32(e, g.code, true);
    dv.setUint16(e + 4, g.x, true);
    dv.setUint16(e + 6, g.y, true);
    dv.setUint16(e + 8, g.w, true);
    dv.setUint16(e + 10, g.h, true);
    out[e + 12] = g.encoding;
    out[e + 13] = g.flags;
    dv.setUint16(e + 14, g.keyColor, true);
    dv.setUint16(e + 16, g.bgColor, true);
    dv.setUint16(e + 18, 0, true);
    dv.setUint32(e + 20, offsets[i], true);
    dv.setUint32(e + 24, g.data.length, true);
    dv.setUint32(e + 28, crc32(g.data), true);
    out.set(g.data, offsets[i]);
  });
  out.set(meta, metaOff);
  const table = out.subarray(tableOff, metaOff);
  dv.setUint32(28, crc32(meta, crc32(table, crc32(out.subarray(0, 28)))), true);
  return out;
}

/** Raw DEFLATE decompression to exactly `expect` bytes; must throw on errors. */
export type Inflate = (data: Uint8Array, expect: number) => Uint8Array;


function unrle(d: Uint8Array, pos: number, w: number, h: number, psize: 1 | 2) {
  const out = new Uint16Array(w * h);
  for (let y = 0; y < h; y++) {
    let x = 0;
    while (x < w) {
      if (pos >= d.length) throw new EtfError('RLE data truncated', 'decode');
      const c = d[pos++];
      const n = (c & 0x7f) + 1;
      if (x + n > w) throw new EtfError('RLE packet crosses row end', 'decode');
      const count = c & 0x80 ? 1 : n;
      if (pos + count * psize > d.length) throw new EtfError('RLE data truncated', 'decode');
      for (let i = 0; i < n; i++) {
        const k = pos + (c & 0x80 ? 0 : i) * psize;
        out[y * w + x + i] = psize === 2 ? (d[k] << 8) | d[k + 1] : d[k];
      }
      pos += count * psize;
      x += n;
    }
  }
  return { px: out, end: pos };
}

/** Decode one glyph's data to w*h RGB565 values, like etf.decode_glyph. */
export function decodeGlyph(g: Glyph, inflate: Inflate): Uint16Array {
  const { data: d, w, h } = g;
  const fromBe = (b: Uint8Array) => {
    const px = new Uint16Array(b.length / 2);
    for (let i = 0; i < px.length; i++) px[i] = (b[2 * i] << 8) | b[2 * i + 1];
    return px;
  };
  const inflated = (data: Uint8Array, expect: number) => {
    let raw: Uint8Array;
    try {
      raw = inflate(data, expect);
    } catch (e) {
      throw new EtfError(`DEFLATE error: ${e instanceof Error ? e.message : e}`, 'decode');
    }
    if (raw.length !== expect) throw new EtfError('DEFLATE size mismatch', 'decode');
    return raw;
  };
  switch (g.encoding) {
    case RAW565:
      if (d.length !== 2 * w * h) throw new EtfError('RAW565 size mismatch', 'decode');
      return fromBe(d);
    case RLE565: {
      const { px, end } = unrle(d, 0, w, h, 2);
      if (end !== d.length) throw new EtfError('RLE565 trailing data', 'decode');
      return px;
    }
    case PAL8_RLE:
    case DEFLATE_PAL8: {
      if (d.length < 2) throw new EtfError('palette truncated', 'decode');
      const n = d[0] | (d[1] << 8);
      if (n < 1 || n > 256 || d.length < 2 + 2 * n) throw new EtfError('bad palette', 'decode');
      const pal = fromBe(d.subarray(2, 2 + 2 * n));
      let idx: ArrayLike<number>;
      if (g.encoding === PAL8_RLE) {
        const r = unrle(d, 2 + 2 * n, w, h, 1);
        if (r.end !== d.length) throw new EtfError('PAL8_RLE trailing data', 'decode');
        idx = r.px;
      } else {
        idx = inflated(d.subarray(2 + 2 * n), w * h);
      }
      const px = new Uint16Array(w * h);
      for (let i = 0; i < px.length; i++) {
        if (idx[i] >= n) throw new EtfError('palette index out of range', 'decode');
        px[i] = pal[idx[i]];
      }
      return px;
    }
    case DEFLATE565:
      return fromBe(inflated(d, 2 * w * h));
    default:
      throw new EtfError(`unknown encoding ${g.encoding}`, 'decode');
  }
}

/**
 * Parse and validate a face (spec section 7). Structural errors throw kind 'open', a data CRC
 * mismatch 'crc' (only with verifyCrc), decoding errors 'decode' (only with an inflate function;
 * without one the glyphs are not decoded).
 */
export function readFace(buf: Uint8Array, opts: { verifyCrc?: boolean; inflate?: Inflate } = {}): Face {
  const fail = (m: string): never => {
    throw new EtfError(m, 'open');
  };
  if (buf.length < HEADER_SIZE) fail('file too small');
  const dv = new DataView(buf.buffer, buf.byteOffset, buf.byteLength);
  if (MAGIC.some((b, i) => buf[i] !== b)) fail('bad magic');
  if (buf[4] !== 1) fail(`unsupported major version ${buf[4]}`);
  const hsize = dv.getUint16(6, true);
  const cw = dv.getUint16(8, true);
  const ch = dv.getUint16(10, true);
  const count = dv.getUint16(12, true);
  const toff = dv.getUint32(16, true);
  const moff = dv.getUint32(20, true);
  const msize = dv.getUint32(24, true);
  if (hsize < HEADER_SIZE || hsize > buf.length) fail('bad header size');
  if (!(cw >= 1 && cw <= 1024 && ch >= 1 && ch <= 1024 && count >= 1 && count <= 256))
    fail('canvas or glyph count out of range');
  const tend = toff + count * ENTRY_SIZE;
  if (toff % 4 || toff < hsize || tend > buf.length) fail('glyph table outside file');
  if (moff && (msize > MAX_META || moff < hsize || moff + msize > buf.length)) fail('metadata outside file');
  if (!moff && msize) fail('metadata size without offset');
  const metaRaw = moff ? buf.subarray(moff, moff + msize) : new Uint8Array(0);
  if (crc32(metaRaw, crc32(buf.subarray(toff, tend), crc32(buf.subarray(0, 28)))) !== dv.getUint32(28, true))
    fail('header CRC mismatch');
  const meta: Record<string, string> = {};
  let text = '';
  try {
    text = new TextDecoder('utf-8', { fatal: true }).decode(metaRaw);
  } catch {
    fail('metadata is not UTF-8');
  }
  for (const line of text.split('\n')) {
    const eq = line.indexOf('=');
    if (eq >= 0) meta[line.slice(0, eq)] = line.slice(eq + 1);
  }
  const face: Face = { canvasW: cw, canvasH: ch, glyphs: [], meta };
  let last = -1;
  for (let i = 0; i < count; i++) {
    const e = toff + i * ENTRY_SIZE;
    const code = dv.getUint32(e, true);
    const [x, y, w, h] = [4, 6, 8, 10].map((o) => dv.getUint16(e + o, true));
    const doff = dv.getUint32(e + 20, true);
    const dsize = dv.getUint32(e + 24, true);
    const label = `glyph U+${code.toString(16).toUpperCase().padStart(4, '0')}`;
    if (code <= last) fail('glyph codes not strictly ascending');
    last = code;
    if (w < 1 || h < 1 || x + w > cw || y + h > ch) fail(`${label} outside canvas`);
    if (doff % 4 || doff < hsize || doff + dsize > buf.length) fail(`${label}: data outside file`);
    if (dsize && ((doff < tend && toff < doff + dsize) || (moff && msize && doff < moff + msize && moff < doff + dsize)))
      fail(`${label}: data overlaps glyph table or metadata`);
    face.glyphs.push({
      code,
      x,
      y,
      w,
      h,
      encoding: buf[e + 12],
      flags: buf[e + 13],
      keyColor: dv.getUint16(e + 14, true),
      bgColor: dv.getUint16(e + 16, true),
      data: buf.subarray(doff, doff + dsize),
    });
  }
  const codes = new Set(face.glyphs.map((g) => g.code));
  const missing = [...Array(10).keys()].filter((d) => !codes.has(0x30 + d));
  if (missing.length) fail(`missing digit glyphs: ${missing}`);
  if (opts.verifyCrc ?? true) {
    for (let i = 0; i < count; i++) {
      const g = face.glyphs[i];
      if (crc32(g.data) !== dv.getUint32(toff + i * ENTRY_SIZE + 28, true))
        throw new EtfError(`glyph U+${g.code.toString(16)}: data CRC mismatch`, 'crc');
    }
  }
  if (opts.inflate) {
    for (const g of face.glyphs) g.pixels = decodeGlyph(g, opts.inflate);
  }
  return face;
}

/** Full-canvas RGB565 image of a decoded glyph (outside the rectangle: bg_color). */
export function renderCanvas(face: Face, g: Glyph): Uint16Array {
  const out = new Uint16Array(face.canvasW * face.canvasH).fill(g.bgColor);
  for (let y = 0; y < g.h; y++) out.set(g.pixels!.subarray(y * g.w, (y + 1) * g.w), (g.y + y) * face.canvasW + g.x);
  return out;
}

/** Glyph code for an image file name: etf.py names (0..9, colon, ...) or a trailing digit. */
export function glyphCodeForFile(fileName: string): number | undefined {
  const stem = fileName.replace(/\.[^.]*$/, '').toLowerCase();
  if (stem in GLYPH_NAMES) return GLYPH_NAMES[stem];
  const m = /(\d)$/.exec(stem);
  return m ? 0x30 + Number(m[1]) : undefined;
}
