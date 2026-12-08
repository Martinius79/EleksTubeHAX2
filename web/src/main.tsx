// SPDX-License-Identifier: GPL-3.0-or-later
// Web UI entry: navigation with hash routes (the clock serves the same page for every path).

import { render } from 'preact';
import { useEffect, useState } from 'preact/hooks';
import { FacesPage } from './pages/faces';
import { FirmwarePage } from './pages/firmware';
import { SettingsPage } from './pages/settings';
import { StatusPage } from './pages/status';
import { WifiPage } from './pages/wifi';
import './style.css';

const PAGES = [
  { path: '', title: 'Status', view: StatusPage },
  { path: 'settings', title: 'Settings', view: SettingsPage },
  { path: 'faces', title: 'Faces', view: FacesPage },
  { path: 'wifi', title: 'WiFi', view: WifiPage },
  { path: 'firmware', title: 'Firmware', view: FirmwarePage },
];

function currentPath(): string {
  return location.hash.replace(/^#\/?/, '');
}

function App() {
  const [path, setPath] = useState(currentPath());
  useEffect(() => {
    const onHash = () => setPath(currentPath());
    addEventListener('hashchange', onHash);
    return () => removeEventListener('hashchange', onHash);
  }, []);
  const page = PAGES.find((p) => p.path === path) ?? PAGES[0];
  const View = page.view;
  useEffect(() => {
    document.title = `${page.title} · EleksTubeHAX2`;
  }, [page]);
  return (
    <>
      <header>
        <span class="brand">EleksTubeHAX2</span>
        <nav>
          {PAGES.map((p) => (
            <a href={`#/${p.path}`} class={p === page ? 'active' : ''} key={p.path}>
              {p.title}
            </a>
          ))}
        </nav>
      </header>
      <main>
        <View />
      </main>
    </>
  );
}

render(<App />, document.getElementById('app')!);
