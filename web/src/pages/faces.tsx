// SPDX-License-Identifier: GPL-3.0-or-later
// Clock faces: choose, upload (.etf from tools/facegen or the face tools), delete.

import { useState } from 'preact/hooks';
import { api, errorText, uploadFace } from '../api';
import { parseFaceFile } from '../settings';
import { kib, Message, Progress, useLoad } from '../util';
import { FaceCreator } from './face-create';

const EMBEDDED = 'minimal'; // built into the firmware, cannot be deleted (D-021)
const FS_RESERVE = 8 * 1024; // kept free by the firmware (api_http.c)

export function FacesPage() {
  const faces = useLoad(api.faces);
  const status = useLoad(api.status);
  const [busy, setBusy] = useState(false);
  const [progress, setProgress] = useState<number>();
  const [msg, setMsg] = useState<{ kind: 'ok' | 'error'; text: string }>();

  const panel = status.data?.display ? `${status.data.display.width}x${status.data.display.height}` : undefined;

  async function run(action: () => Promise<unknown>, done: string) {
    setBusy(true);
    setMsg(undefined);
    try {
      await action();
      setMsg({ kind: 'ok', text: done });
      faces.reload();
    } catch (e) {
      setMsg({ kind: 'error', text: errorText(e) });
    } finally {
      setBusy(false);
      setProgress(undefined);
    }
  }

  function onFile(e: Event) {
    const input = e.target as HTMLInputElement;
    const file = input.files?.[0];
    input.value = '';
    if (!file) return;
    const parsed = parseFaceFile(file.name);
    if (!parsed) {
      setMsg({ kind: 'error', text: 'Expected a file like "my-face_135x240.etf" (a-z, 0-9, -).' });
      return;
    }
    if (panel && parsed.size && parsed.size !== panel) {
      setMsg({ kind: 'error', text: `This file is for ${parsed.size} panels, this clock has ${panel}.` });
      return;
    }
    const st = faces.data?.storage;
    if (st && !st.mounted) {
      setMsg({ kind: 'error', text: 'The storage is not available - format it first (below).' });
      return;
    }
    if (st && file.size > st.total - st.used - FS_RESERVE) {
      const room = Math.max(0, st.total - st.used - FS_RESERVE);
      setMsg({ kind: 'error', text: `Not enough space: the file has ${kib(file.size)}, ${kib(room)} are free. Delete a face first.` });
      return;
    }
    setProgress(0);
    run(() => uploadFace(parsed.name, file, setProgress), `Face "${parsed.name}" uploaded.`);
  }

  function format() {
    if (!confirm('Erase the storage? All uploaded faces are deleted; the built-in face stays.')) return;
    run(() => api.formatStorage(), 'Storage formatted.');
  }

  if (faces.error) return <Message kind="error">{faces.error}</Message>;
  const f = faces.data;
  const st = f?.storage;
  return (
    <>
      <section class="card">
        <h2>Clock faces</h2>
        {!f && <p>Loading…</p>}
        {f && (
          <ul class="list">
            {f.faces.map((name) => (
              <li key={name} class={name === f.active ? 'active' : ''}>
                <span>
                  {name}
                  {name === f.active && <small> (shown)</small>}
                </span>
                <span class="row">
                  <button
                    class="small"
                    disabled={busy || name === f.active}
                    onClick={() => run(() => api.patch({ 'clock.face': name }), `Showing "${name}".`)}
                  >
                    Use
                  </button>
                  <button
                    class="small danger"
                    disabled={busy || name === EMBEDDED}
                    onClick={() => confirm(`Delete the face "${name}"?`) && run(() => api.deleteFace(name), `Deleted "${name}".`)}
                  >
                    Delete
                  </button>
                </span>
              </li>
            ))}
          </ul>
        )}
        {st?.mounted && (
          <>
            <Progress value={st.total ? st.used / st.total : 0} />
            <small>
              Storage: {kib(st.used)} of {kib(st.total)} used, {kib(Math.max(0, st.total - st.used))} free
            </small>
          </>
        )}
        {st && !st.mounted && (
          <Message kind="error">The storage cannot be read (never formatted or damaged). Only the built-in face is available.</Message>
        )}
      </section>
      <section class="card">
        <h2>Upload a face</h2>
        <p>
          A <code>.etf</code> file{panel ? ` for ${panel} panels` : ''}; a face with the same name is replaced.
        </p>
        <input type="file" accept=".etf" disabled={busy} onChange={onFile} />
        {progress !== undefined && <Progress value={progress} />}
      </section>
      {status.data?.display && (
        <FaceCreator
          width={status.data.display.width}
          height={status.data.display.height}
          free={st?.mounted ? Math.max(0, st.total - st.used - FS_RESERVE) : undefined}
          busy={busy}
          onUploaded={() => faces.reload()}
        />
      )}
      {st && (
        <section class="card">
          <h2>Storage</h2>
          <p>
            Formatting erases every uploaded face{st.mounted ? '' : ' and makes the storage usable again'}. The built-in
            face always stays.
          </p>
          <button class="danger" disabled={busy} onClick={format}>
            Format storage
          </button>
        </section>
      )}
      {msg && <Message kind={msg.kind}>{msg.text}</Message>}
    </>
  );
}
