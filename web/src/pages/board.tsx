// SPDX-License-Identifier: GPL-3.0-or-later
// Board profile choice (P5.3): which clock hardware the firmware drives; applies after a restart.

import { useState } from 'preact/hooks';
import { api, errorText } from '../api';
import { Message, useLoad } from '../util';

export function BoardCard() {
  const boards = useLoad(api.boards);
  const [choice, setChoice] = useState<string>();
  const [note, setNote] = useState<{ kind: 'ok' | 'error'; text: string }>();
  const b = boards.data;
  if (!b) return null;
  const current = b.stored || b.active;
  const selected = choice ?? current;

  async function apply() {
    if (!confirm(`Use the profile "${selected}" and restart? A wrong profile can leave the displays dark.`)) return;
    try {
      await api.setBoard(selected);
      await api.reboot();
      setNote({ kind: 'ok', text: 'Saved, restarting.' });
    } catch (e) {
      setNote({ kind: 'error', text: errorText(e) });
    }
  }

  return (
    <section class="card">
      <h2>Board profile</h2>
      <p>
        <small>
          The clock hardware the firmware drives.{b.safe_mode ? ' In safe mode no profile is active.' : ''} Change it only if
          the displays or buttons do not work.
        </small>
      </p>
      <div class="row">
        <select value={selected} onChange={(e) => setChoice((e.target as HTMLSelectElement).value)}>
          {!current && <option value="">(none)</option>}
          {b.boards.map((x) => (
            <option value={x.id} key={x.id}>
              {x.name} ({x.id})
            </option>
          ))}
        </select>
        <button class="primary" disabled={!selected || (selected === current && !b.safe_mode)} onClick={apply}>
          Save and restart
        </button>
      </div>
      {note && <Message kind={note.kind}>{note.text}</Message>}
    </section>
  );
}
