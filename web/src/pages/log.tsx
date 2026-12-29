// SPDX-License-Identifier: GPL-3.0-or-later
// Log of the clock: the last lines, also from before a restart or crash.

import { useEffect, useRef, useState } from 'preact/hooks';
import { api } from '../api';
import { Message, useLoad } from '../util';

function LogText() {
  const log = useLoad(api.log, 3000);
  const box = useRef<HTMLPreElement>(null);
  const follow = useRef(true); // stay at the end unless the user scrolled up
  useEffect(() => {
    if (box.current && follow.current) box.current.scrollTop = box.current.scrollHeight;
  }, [log.data]);
  return (
    <>
      {log.error && <Message kind="error">{log.error}</Message>}
      <pre
        class="log"
        ref={box}
        onScroll={(e) => {
          const el = e.currentTarget as HTMLPreElement;
          follow.current = el.scrollHeight - el.scrollTop - el.clientHeight < 20;
        }}
      >
        {log.data ?? ''}
      </pre>
    </>
  );
}

export function LogCard() {
  const [open, setOpen] = useState(false);
  return (
    <section class="card">
      <h2>Log</h2>
      <p>
        <small>The last lines, also from before a restart or crash. Numbers in brackets: milliseconds since the start.</small>
      </p>
      {open && <LogText />}
      <div class="row">
        <button onClick={() => setOpen(!open)}>{open ? 'Hide' : 'Show'}</button>
        <a href="/api/log" download="clock-log.txt">
          Download
        </a>
      </div>
    </section>
  );
}
