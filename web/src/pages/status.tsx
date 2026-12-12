// SPDX-License-Identifier: GPL-3.0-or-later
// Overview: time, face, network and system state; restart.

import { useState } from 'preact/hooks';
import { api, errorText } from '../api';
import { duration, kib, Message, signal, useLoad } from '../util';
import { BoardCard } from './board';
import { LogCard } from './log';

const SOURCES: Record<string, string> = {
  ntp: 'internet (NTP)',
  rtc: 'clock chip (RTC)',
  manual: 'set by hand',
  none: 'not set',
};

export function StatusPage() {
  const status = useLoad(api.status, 5000);
  const system = useLoad(api.system, 15000);
  const [note, setNote] = useState('');
  const [wipeFaces, setWipeFaces] = useState(false);
  const s = status.data;
  const y = system.data;

  async function restart() {
    if (!confirm('Restart the clock?')) return;
    try {
      await api.reboot();
      setNote('Restarting - the page reconnects in a few seconds.');
    } catch (e) {
      setNote(errorText(e));
    }
  }

  async function factoryReset() {
    const what = wipeFaces ? 'all settings, the WiFi credentials and the uploaded faces' : 'all settings and the WiFi credentials';
    if (!confirm(`Factory reset: ${what} are erased and the clock restarts. Afterwards it opens its setup network. Continue?`)) return;
    try {
      await api.factoryReset(wipeFaces);
      setNote('Reset done, restarting. Join the setup network of the clock to configure it again.');
    } catch (e) {
      setNote(errorText(e));
    }
  }

  return (
    <>
      {status.error && <Message kind="error">{status.error}</Message>}
      {s && (
        <section class="card">
          <h2>{s.name}</h2>
          <dl>
            <dt>Time</dt>
            <dd>
              {s.time.local.replace('T', ' ')} <small>({SOURCES[s.time.source] ?? s.time.source})</small>
            </dd>
            <dt>Clock face</dt>
            <dd>{s.face || 'none (displays off)'}</dd>
            <dt>WiFi</dt>
            <dd>
              {s.wifi.state === 'connected'
                ? `${s.wifi.ssid}, ${s.wifi.ip}, signal ${signal(s.wifi.rssi)} (${s.wifi.rssi} dBm)`
                : s.wifi.state}
            </dd>
            <dt>Network name</dt>
            <dd>{s.wifi.host}.local</dd>
            <dt>Running for</dt>
            <dd>{duration(s.uptime)}</dd>
          </dl>
        </section>
      )}
      {y && (
        <section class="card">
          <h2>System</h2>
          <dl>
            <dt>Firmware</dt>
            <dd>
              {y.version} <small>(built {y.built}, ESP-IDF {y.idf})</small>
            </dd>
            <dt>Board</dt>
            <dd>
              {y.board_name} <small>({y.board}, {y.chip})</small>
            </dd>
            <dt>Free memory</dt>
            <dd>
              {kib(y.heap.free)} <small>(lowest {kib(y.heap.minimum)}, largest block {kib(y.heap.largest)})</small>
              {y.psram && <small> + {kib(y.psram.free)} PSRAM</small>}
            </dd>
          </dl>
          {y.coredump && (
            <div class="crash">
              <strong>Crash report stored</strong>
              <small>
                {y.coredump.reason ?? 'crash'}
                {y.coredump.task ? ` in task ${y.coredump.task}` : ''}
                {y.coredump.pc ? ` at ${y.coredump.pc}` : ''} ({kib(y.coredump.size)}, firmware ELF {y.coredump.elf_sha256 ?? '?'})
              </small>
              {y.coredump.backtrace && <code>{y.coredump.backtrace}</code>}
              <div class="row">
                <a href="/api/system/coredump" download>
                  Download
                </a>
                <button class="small" onClick={() => api.deleteCoredump().then(system.reload, (e) => setNote(errorText(e)))}>
                  Delete
                </button>
              </div>
            </div>
          )}
          <div class="row">
            <button onClick={restart}>Restart</button>
            <button class="danger" onClick={factoryReset}>
              Factory reset
            </button>
            <label class="row">
              <input type="checkbox" checked={wipeFaces} onChange={(e) => setWipeFaces((e.target as HTMLInputElement).checked)} />
              <small>also erase uploaded faces</small>
            </label>
          </div>
          {note && <Message kind="info">{note}</Message>}
        </section>
      )}
      <BoardCard />
      <LogCard />
    </>
  );
}
