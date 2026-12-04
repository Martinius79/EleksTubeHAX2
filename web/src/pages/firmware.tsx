// SPDX-License-Identifier: GPL-3.0-or-later
// Firmware update (P5.1): upload the app image, wait for the restart, show the confirmation.

import { useState } from 'preact/hooks';
import { api, errorText, uploadFirmware } from '../api';
import { Message, Progress, sleep, useLoad } from '../util';

type Phase = 'idle' | 'upload' | 'restart' | 'done' | 'error';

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
      <section class="card">
        <h2>Update</h2>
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
