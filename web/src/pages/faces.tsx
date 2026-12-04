// SPDX-License-Identifier: GPL-3.0-or-later
// Clock faces: choose, upload (.etf from tools/facegen or the face tools), delete.

import { useState } from 'preact/hooks';
import { api, errorText, uploadFace } from '../api';
import { parseFaceFile } from '../settings';
import { Message, Progress, useLoad } from '../util';

const EMBEDDED = 'minimal'; // built into the firmware, cannot be deleted (D-021)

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
    setProgress(0);
    run(() => uploadFace(parsed.name, file, setProgress), `Face "${parsed.name}" uploaded.`);
  }

  if (faces.error) return <Message kind="error">{faces.error}</Message>;
  const f = faces.data;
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
      </section>
      <section class="card">
        <h2>Upload a face</h2>
        <p>
          A <code>.etf</code> file{panel ? ` for ${panel} panels` : ''}; a face with the same name is replaced.
        </p>
        <input type="file" accept=".etf" disabled={busy} onChange={onFile} />
        {progress !== undefined && <Progress value={progress} />}
      </section>
      {msg && <Message kind={msg.kind}>{msg.text}</Message>}
    </>
  );
}
