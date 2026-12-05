// SPDX-License-Identifier: GPL-3.0-or-later
// Firmware update: from the newest GitHub release (P5.2) or by uploading the app image (P5.1);
// waits for the restart and shows the confirmation.

import { useEffect, useState } from 'preact/hooks';
import { api, errorText, type UpdateState, uploadFirmware } from '../api';
import { Message, Progress, sleep, useLoad } from '../util';

type Phase = 'idle' | 'upload' | 'restart' | 'done' | 'error';

const MODES: [number, string][] = [
  [0, 'Only when I ask'],
  [1, 'Check daily'],
  [2, 'Check daily, install at night'],
];

/** Update from the newest release of the configured source (GitHub by default). */
function OnlineUpdate({ onInstalling, busy }: { onInstalling: (version: string) => void; busy: boolean }) {
  const [u, setU] = useState<UpdateState>();
  const [error, setError] = useState('');
  const [poll, setPoll] = useState(false);

  async function load() {
    try {
      const s = await api.update();
      setU(s);
      setError('');
      return s;
    } catch (e) {
      setError(errorText(e));
      return undefined;
    }
  }

  useEffect(() => {
    load();
  }, []);

  // follow a running check or download
  useEffect(() => {
    if (!poll) return;
    const id = setInterval(async () => {
      const s = await load();
      if (!s || s.state === 'idle') setPoll(false);
      if (s?.state === 'restarting') {
        setPoll(false);
        onInstalling(s.latest);
      }
    }, 1000);
    return () => clearInterval(id);
  }, [poll]);

  async function start(install: boolean) {
    if (install && !confirm(`Install ${u?.latest}? The clock restarts afterwards; settings and faces are kept.`)) return;
    try {
      await (install ? api.updateInstall() : api.updateCheck());
      setU((s) => s && { ...s, state: install ? 'downloading' : 'checking', error: '' });
      setPoll(true);
    } catch (e) {
      setError(errorText(e));
    }
  }

  async function setMode(mode: number) {
    try {
      await api.patch({ 'upd.mode': mode });
      setU((s) => s && { ...s, mode });
    } catch (e) {
      setError(errorText(e));
    }
  }

  const running = u && u.state !== 'idle';
  return (
    <section class="card">
      <h2>Online update</h2>
      {error && <Message kind="error">{error}</Message>}
      {u && (
        <>
          <dl>
            <dt>Newest release</dt>
            <dd>
              {u.latest || 'not checked yet'}
              {u.checked > 0 && <small> (checked {new Date(u.checked * 1000).toLocaleString()})</small>}
            </dd>
            <dt>Image</dt>
            <dd>
              {u.variant} <small>from {u.repo}</small>
            </dd>
          </dl>
          {u.error && <Message kind="error">{u.error}</Message>}
          {u.latest && !u.available && !u.error && <Message kind="ok">This clock runs the newest release.</Message>}
          {u.state === 'downloading' && (
            <>
              <Progress value={u.total ? u.done / u.total : 0} />
              <p>Downloading and writing…</p>
            </>
          )}
          {u.state === 'checking' && <p>Checking…</p>}
          <div class="row">
            <button type="button" disabled={running || busy} onClick={() => start(false)}>
              Check now
            </button>
            {u.available && (
              <button type="button" class="primary" disabled={running || busy} onClick={() => start(true)}>
                Install {u.latest}
              </button>
            )}
          </div>
          <div class="field">
            <label for="upd-mode">Automatically</label>
            <select id="upd-mode" value={String(u.mode)} onChange={(e) => setMode(Number((e.target as HTMLSelectElement).value))}>
              {MODES.map(([v, label]) => (
                <option value={v} key={v}>
                  {label}
                </option>
              ))}
            </select>
          </div>
          {u.mode === 2 && !u.auto_ok && (
            <Message kind="info">
              This is a development build ({u.running}); it is only replaced when you install by hand.
            </Message>
          )}
        </>
      )}
    </section>
  );
}

export function FirmwarePage() {
  const ota = useLoad(api.ota);
  const [phase, setPhase] = useState<Phase>('idle');
  const [progress, setProgress] = useState(0);
  const [text, setText] = useState('');

  async function waitForRestart(version: string) {
    setPhase('restart');
    await sleep(4000);
    for (let i = 0; i < 60; i++) {
      try {
        const s = await api.ota();
        if (s.version === version) {
          setPhase('done');
          setText(
            s.state === 'pending'
              ? `Firmware ${version} is running. It confirms itself within a minute; until then a reset returns to the previous one.`
              : `Firmware ${version} is running.`,
          );
          ota.reload();
          return;
        }
      } catch {
        // still restarting
      }
      await sleep(2000);
    }
    setPhase('error');
    setText('The clock did not come back within two minutes. Check it, then reload this page.');
  }

  async function onFile(e: Event) {
    const input = e.target as HTMLInputElement;
    const file = input.files?.[0];
    input.value = '';
    if (!file) return;
    if (!confirm(`Install ${file.name} (${Math.round(file.size / 1024)} KB)? The clock restarts afterwards.`)) return;
    setPhase('upload');
    setProgress(0);
    setText('');
    try {
      const res = await uploadFirmware(file, setProgress);
      await waitForRestart(res.version);
    } catch (err) {
      setPhase('error');
      setText(errorText(err));
    }
  }

  const o = ota.data;
  return (
    <>
      <section class="card">
        <h2>Installed firmware</h2>
        {ota.error && <Message kind="error">{ota.error}</Message>}
        {o && (
          <dl>
            <dt>Running</dt>
            <dd>
              {o.version} <small>(slot {o.running}, {o.state === 'pending' ? 'not confirmed yet' : 'confirmed'})</small>
            </dd>
            <dt>Previous</dt>
            <dd>{o.other_version ? `${o.other_version} (slot ${o.other})` : 'none'}</dd>
            <dt>Automatic return</dt>
            <dd>
              {o.rollback_supported
                ? 'yes - a new firmware that does not start properly is replaced by the previous one'
                : 'no - this firmware was built without rollback support'}
            </dd>
          </dl>
        )}
      </section>
      <OnlineUpdate onInstalling={waitForRestart} busy={phase === 'upload' || phase === 'restart'} />
      <section class="card">
        <h2>Update from a file</h2>
        <p>
          Choose <code>elekstubehax2.bin</code> built for this clock's variant. Other files are refused before anything is
          written. Settings and faces are kept.
        </p>
        <input type="file" accept=".bin" disabled={phase === 'upload' || phase === 'restart'} onChange={onFile} />
        {phase === 'upload' && (
          <>
            <Progress value={progress} />
            <p>{progress < 1 ? 'Sending…' : 'Checking and writing…'}</p>
          </>
        )}
        {phase === 'restart' && <p>Restarting, waiting for the clock…</p>}
        {phase === 'done' && <Message kind="ok">{text}</Message>}
        {phase === 'error' && <Message kind="error">{text}</Message>}
      </section>
    </>
  );
}
