// SPDX-License-Identifier: GPL-3.0-or-later
// WiFi: state, scan, change network.

import { useState } from 'preact/hooks';
import { api, errorText, type Network } from '../api';
import { Message, signal, useLoad } from '../util';

export function WifiPage() {
  const wifi = useLoad(api.wifi, 5000);
  const [networks, setNetworks] = useState<Network[]>();
  const [scanning, setScanning] = useState(false);
  const [ssid, setSsid] = useState('');
  const [password, setPassword] = useState('');
  const [msg, setMsg] = useState<{ kind: 'ok' | 'error' | 'info'; text: string }>();

  async function scan() {
    setScanning(true);
    setMsg(undefined);
    try {
      setNetworks(await api.scan());
    } catch (e) {
      setMsg({ kind: 'error', text: errorText(e) });
    } finally {
      setScanning(false);
    }
  }

  async function connect(e: Event) {
    e.preventDefault();
    if (!confirm(`Connect the clock to "${ssid}"? If this fails, set it up again over USB or the setup network.`)) return;
    try {
      await api.setWifi(ssid, password);
      setPassword('');
      setMsg({ kind: 'info', text: `Connecting to "${ssid}" - the clock may get a new address; open ${wifi.data?.host ?? 'it'}.local then.` });
    } catch (err) {
      setMsg({ kind: 'error', text: errorText(err) });
    }
  }

  const w = wifi.data;
  return (
    <>
      <section class="card">
        <h2>Connection</h2>
        {wifi.error && <Message kind="error">{wifi.error}</Message>}
        {w && (
          <dl>
            <dt>State</dt>
            <dd>{w.state}</dd>
            <dt>Network</dt>
            <dd>{w.ssid || '-'}</dd>
            {w.state === 'connected' && (
              <>
                <dt>Address</dt>
                <dd>
                  {w.ip} <small>({w.host}.local)</small>
                </dd>
                <dt>Signal</dt>
                <dd>
                  {signal(w.rssi)} <small>({w.rssi} dBm)</small>
                </dd>
              </>
            )}
            {w.ap && (
              <>
                <dt>Setup network</dt>
                <dd>
                  {w.ap_ssid} <small>(open at 192.168.4.1, {w.ap_clients} connected)</small>
                </dd>
              </>
            )}
            {w.state === 'connecting' && w.retries > 0 && (
              <>
                <dt>Attempts</dt>
                <dd>
                  {w.retries} <small>(last reason {w.reason})</small>
                </dd>
              </>
            )}
          </dl>
        )}
      </section>
      <section class="card">
        <h2>Change network</h2>
        <button onClick={scan} disabled={scanning}>
          {scanning ? 'Searching…' : 'Search networks'}
        </button>
        {networks && (
          <ul class="list">
            {networks.map((n) => (
              <li key={n.ssid + n.rssi}>
                <button class="link" onClick={() => setSsid(n.ssid)}>
                  {n.ssid || '(hidden)'}
                </button>
                <small>
                  {signal(n.rssi)}
                  {n.open ? ', open' : ''}
                </small>
              </li>
            ))}
          </ul>
        )}
        <form onSubmit={connect}>
          <div class="field">
            <label for="ssid">Network name</label>
            <input id="ssid" required maxLength={32} value={ssid} onInput={(e) => setSsid((e.target as HTMLInputElement).value)} />
          </div>
          <div class="field">
            <label for="pass">Password</label>
            <input
              id="pass"
              type="password"
              autocomplete="new-password"
              maxLength={63}
              value={password}
              onInput={(e) => setPassword((e.target as HTMLInputElement).value)}
            />
          </div>
          <button type="submit" class="primary" disabled={!ssid}>
            Connect
          </button>
        </form>
      </section>
      {msg && <Message kind={msg.kind}>{msg.text}</Message>}
    </>
  );
}
