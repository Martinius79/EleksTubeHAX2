// SPDX-License-Identifier: GPL-3.0-or-later
// Create a clock face from images in the browser: fit to the panel size, encode as .etf
// (src/etf.ts), preview and upload (P4.7).

import { useEffect, useRef, useState } from 'preact/hooks';
import { errorText, uploadFace } from '../api';
import { buildFace, ENC_NAMES, type GlyphReport, glyphCodeForFile, type Image565, rgb565ToRgba, rgbaTo565, writeFace } from '../etf';
import { cutSheet, type Picture, SheetError } from '../sheet';
import { addMissingSigns, CODE_AM, CODE_PM } from '../signs';
import { kib, Message, Progress } from '../util';

const NAME_RE = /^[a-z0-9-]{1,31}$/;
const SHEET_PIXELS = 6e6; // enough for ten images of 240x480 and more
const isDigit = (code: number) => code >= 0x30 && code <= 0x39;
const LABELS: Record<number, string> = { 0x20: 'blank', 0x3a: ':', 0x2d: '-', 0x2e: '.', 0xe000: 'AM', 0xe001: 'PM' };
const label = (code: number) => LABELS[code] ?? String.fromCharCode(code);

/**
 * Draw an image on a panel-sized canvas like etf.load_image: shrink to fit (never enlarge), centre,
 * fill the rest with the colour of the image's top-left pixel.
 */
async function fitImage(file: File, w: number, h: number): Promise<Image565> {
  const bmp = await createImageBitmap(file);
  try {
    const canvas = document.createElement('canvas');
    canvas.width = w;
    canvas.height = h;
    const ctx = canvas.getContext('2d', { willReadFrequently: true })!;
    ctx.drawImage(bmp, 0, 0, 1, 1, 0, 0, 1, 1); // top-left source pixel
    const [r, g, b] = ctx.getImageData(0, 0, 1, 1).data;
    ctx.fillStyle = `rgb(${r},${g},${b})`;
    ctx.fillRect(0, 0, w, h);
    const scale = Math.min(1, w / bmp.width, h / bmp.height);
    const dw = Math.max(1, Math.round(bmp.width * scale));
    const dh = Math.max(1, Math.round(bmp.height * scale));
    ctx.imageSmoothingEnabled = true;
    ctx.imageSmoothingQuality = 'high';
    ctx.drawImage(bmp, Math.floor((w - dw) / 2), Math.floor((h - dh) / 2), dw, dh);
    return rgbaTo565(ctx.getImageData(0, 0, w, h).data, w, h);
  } finally {
    bmp.close();
  }
}

/** The whole picture, made smaller if the browser would need too much memory for it. */
async function readPicture(file: File): Promise<Picture> {
  const bmp = await createImageBitmap(file);
  try {
    const scale = Math.min(1, Math.sqrt(SHEET_PIXELS / (bmp.width * bmp.height)));
    const canvas = document.createElement('canvas');
    canvas.width = Math.max(1, Math.round(bmp.width * scale));
    canvas.height = Math.max(1, Math.round(bmp.height * scale));
    const ctx = canvas.getContext('2d', { willReadFrequently: true })!;
    ctx.fillStyle = '#000';
    ctx.fillRect(0, 0, canvas.width, canvas.height);
    ctx.imageSmoothingQuality = 'high';
    ctx.drawImage(bmp, 0, 0, canvas.width, canvas.height);
    return { rgba: ctx.getImageData(0, 0, canvas.width, canvas.height).data, w: canvas.width, h: canvas.height };
  } finally {
    bmp.close();
  }
}

function Preview({ img }: { img: Image565 }) {
  const ref = useRef<HTMLCanvasElement>(null);
  useEffect(() => {
    const c = ref.current;
    if (!c) return;
    c.width = img.w;
    c.height = img.h;
    c.getContext('2d')!.putImageData(new ImageData(rgb565ToRgba(img.px) as Uint8ClampedArray<ArrayBuffer>, img.w, img.h), 0, 0);
  }, [img]);
  return <canvas ref={ref} />;
}

interface Built {
  data: Uint8Array;
  report: GlyphReport[];
}

export function FaceCreator(props: { width: number; height: number; free?: number; busy: boolean; onUploaded: (name: string) => void }) {
  const { width, height } = props;
  const [images, setImages] = useState<Map<number, Image565>>();
  const [made, setMade] = useState<number[]>([]); // signs made from the digits, not picked
  const [sheet, setSheet] = useState<string>(); // the digits come from one picture: what was found
  const [ignored, setIgnored] = useState<string[]>([]);
  const [name, setName] = useState('');
  const [built, setBuilt] = useState<Built>();
  const [working, setWorking] = useState(false);
  const [progress, setProgress] = useState<number>();
  const [msg, setMsg] = useState<{ kind: 'ok' | 'error'; text: string }>();

  async function onFiles(e: Event) {
    const input = e.target as HTMLInputElement;
    const files = [...(input.files ?? [])];
    input.value = '';
    if (!files.length) return;
    setMsg(undefined);
    setBuilt(undefined);
    setWorking(true);
    try {
      const map = new Map<number, Image565>();
      const skipped: string[] = [];
      const only = files.length === 1 ? glyphCodeForFile(files[0].name) : undefined;
      if (files.length === 1 && (only === undefined || isDigit(only))) {
        // a single picture that is no sign: all digits are in it
        await new Promise((done) => setTimeout(done, 20)); // show that it is working first
        const found = cutSheet(await readPicture(files[0]), width, height);
        setMade(addMissingSigns(found.images));
        setImages(found.images);
        setIgnored([]);
        setSheet(
          `${found.cols} x ${found.rows} places found. ` +
            (found.sure ? 'Check the digits; a wrong one can be changed below its image.' : 'The order of the digits is a guess: check it and change wrong ones below the images.'),
        );
        return;
      }
      for (const f of files.sort((a, b) => a.name.localeCompare(b.name, undefined, { numeric: true }))) {
        const code = glyphCodeForFile(f.name);
        if (code === undefined) skipped.push(f.name);
        else map.set(code, await fitImage(f, width, height));
      }
      if (images && map.size && ![...map.keys()].some(isDigit)) {
        // only signs picked: they join the digits picked before
        for (const [c, img] of images) if (!map.has(c) && !made.includes(c)) map.set(c, img);
      } else {
        setSheet(undefined);
      }
      setMade(addMissingSigns(map));
      setImages(map);
      setIgnored(skipped);
      const missing = [...Array(10).keys()].filter((d) => !map.has(0x30 + d));
      if (missing.length) setMsg({ kind: 'error', text: `Images for the digits ${missing.join(', ')} are missing.` });
    } catch (err) {
      setMsg({ kind: 'error', text: err instanceof SheetError ? err.message : `Cannot read an image: ${errorText(err)}` });
    } finally {
      setWorking(false);
    }
  }

  /** The image of `from` is the digit `to`: the two change places. */
  function swap(from: number, to: number) {
    const map = new Map(images);
    map.set(from, images!.get(to)!);
    map.set(to, images!.get(from)!);
    setImages(map);
    setBuilt(undefined);
  }

  /** Every image is the next digit, 9 becomes 0. */
  function shift() {
    const map = new Map(images);
    for (let d = 0; d < 10; d++) map.set(0x30 + ((d + 1) % 10), images!.get(0x30 + d)!);
    setImages(map);
    setBuilt(undefined);
  }

  /** Forget everything picked and typed here; faces on the clock are not touched. */
  function clear() {
    setImages(undefined);
    setMade([]);
    setSheet(undefined);
    setIgnored([]);
    setName('');
    setBuilt(undefined);
    setMsg(undefined);
  }

  function encode(skip: number[] = []): Built | undefined {
    if (!images) return undefined;
    const report: GlyphReport[] = [];
    try {
      const face = buildFace(new Map([...images].filter(([c]) => !skip.includes(c))), { name: name || 'Custom face', generator: 'EleksTubeHAX2 web UI' }, report);
      const b = { data: writeFace(face), report };
      setBuilt(b);
      return b;
    } catch (err) {
      setMsg({ kind: 'error', text: errorText(err) });
      return undefined;
    }
  }

  async function upload() {
    let b = built ?? encode();
    if (b && props.free !== undefined && b.data.length > props.free) {
      // little space: without the AM / PM made here, the clock draws plain ones then
      b = encode([CODE_AM, CODE_PM].filter((c) => made.includes(c)));
    }
    if (!b) return;
    if (props.free !== undefined && b.data.length > props.free) {
      setMsg({ kind: 'error', text: `The face needs ${kib(b.data.length)}, only ${kib(props.free)} are free. Delete a face first.` });
      return;
    }
    setWorking(true);
    setProgress(0);
    setMsg(undefined);
    try {
      await uploadFace(name, new Blob([b.data as Uint8Array<ArrayBuffer>]), setProgress);
      setMsg({ kind: 'ok', text: `Face "${name}" stored on the clock.` });
      props.onUploaded(name);
    } catch (err) {
      setMsg({ kind: 'error', text: errorText(err) });
    } finally {
      setWorking(false);
      setProgress(undefined);
    }
  }

  function download() {
    const b = built ?? encode();
    if (!b) return;
    const a = document.createElement('a');
    a.href = URL.createObjectURL(new Blob([b.data as Uint8Array<ArrayBuffer>], { type: 'application/octet-stream' }));
    a.download = `${name || 'face'}_${width}x${height}.etf`;
    a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 1000);
  }

  const complete = images && [...Array(10).keys()].every((d) => images.has(0x30 + d));
  const nameOk = NAME_RE.test(name);
  const busy = props.busy || working;
  return (
    <section class="card">
      <h2>Create a face from images</h2>
      <p>
        Pick one image per digit, named <code>0.png</code> … <code>9.png</code> (or ending in the digit, e.g. <code>clock_7.bmp</code>);
        optional <code>blank</code>, <code>colon</code>, <code>am</code>, <code>pm</code>. Images are shrunk to fit {width}x{height} and
        centred on the colour of their top-left pixel. Missing signs of the four-digit clock (colon, AM, PM) are made from the digits; to
        use your own, pick <code>colon.png</code> etc. afterwards. It gets better with a picture of the unlit tube, <code>blank.png</code>.
      </p>
      <p>
        Or pick one picture with all ten digits, in rows or in one line, with gaps between them on an even background or as finished images
        side by side.
      </p>
      <div class="row">
        <input type="file" accept="image/*" multiple disabled={busy} onChange={onFiles} />
        <button disabled={busy || !(images || msg)} onClick={clear}>
          Clear
        </button>
      </div>
      {ignored.length > 0 && <small>Ignored (no digit in the name): {ignored.join(', ')}</small>}
      {sheet && (
        <div class="row">
          <small>{sheet}</small>
          <button disabled={busy} onClick={shift} title="Every image becomes the next digit, 9 becomes 0">
            Shift by one
          </button>
        </div>
      )}
      {images && images.size > 0 && (
        <div class="glyphs">
          {[...images.keys()]
            .sort((a, b) => a - b)
            .map((code) => (
              <figure key={code}>
                <Preview img={images.get(code)!} />
                <figcaption>
                  {sheet && isDigit(code) ? (
                    <select
                      aria-label={`Digit of image ${label(code)}`}
                      value={code}
                      disabled={busy}
                      onChange={(e) => swap(code, Number((e.target as HTMLSelectElement).value))}
                    >
                      {[...Array(10).keys()].map((d) => (
                        <option key={d} value={0x30 + d}>
                          {d}
                        </option>
                      ))}
                    </select>
                  ) : (
                    label(code)
                  )}
                  {made.includes(code) && ' (made)'}
                </figcaption>
              </figure>
            ))}
        </div>
      )}
      {complete && (
        <>
          <div class="field">
            <label for="face-name">Name on the clock (a-z, 0-9, -)</label>
            <input
              id="face-name"
              value={name}
              placeholder="my-face"
              onInput={(e) => {
                setName((e.target as HTMLInputElement).value.toLowerCase());
                setBuilt(undefined);
              }}
            />
          </div>
          <div class="row">
            <button class="primary" disabled={busy || !nameOk} onClick={upload}>
              Upload to the clock
            </button>
            <button disabled={busy} onClick={download}>
              Download .etf
            </button>
          </div>
          {built && (
            <small>
              {kib(built.data.length)} –{' '}
              {[...new Set(built.report.map((r) => ENC_NAMES[r.encoding]))].join(', ')}
            </small>
          )}
        </>
      )}
      {progress !== undefined && <Progress value={progress} />}
      {msg && <Message kind={msg.kind}>{msg.text}</Message>}
    </section>
  );
}
