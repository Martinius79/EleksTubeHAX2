// SPDX-License-Identifier: GPL-3.0-or-later
// Small shared pieces: data loading hook, messages, formatting.

import type { ComponentChildren } from 'preact';
import { useCallback, useEffect, useState } from 'preact/hooks';
import { errorText } from './api';

export interface Loaded<T> {
  data?: T;
  error?: string;
  loading: boolean;
  reload: () => void;
}

/** Load data once (and on reload()); optionally refresh every `everyMs`. */
export function useLoad<T>(load: () => Promise<T>, everyMs = 0): Loaded<T> {
  const [state, setState] = useState<{ data?: T; error?: string; loading: boolean }>({
    loading: true,
  });
  const reload = useCallback(() => {
    setState((s) => ({ ...s, loading: true }));
    load().then(
      (data) => setState({ data, loading: false }),
      (e) => setState((s) => ({ ...s, error: errorText(e), loading: false })),
    );
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);
  useEffect(() => {
    reload();
    if (!everyMs) return;
    const id = setInterval(reload, everyMs);
    return () => clearInterval(id);
  }, [reload, everyMs]);
  return { ...state, reload };
}

export function Message({ kind, children }: { kind: 'error' | 'ok' | 'info'; children: ComponentChildren }) {
  return <p class={`msg ${kind}`}>{children}</p>;
}

export function Progress({ value }: { value: number }) {
  return (
    <div class="progress" role="progressbar" aria-valuenow={Math.round(value * 100)}>
      <div style={{ width: `${Math.round(value * 100)}%` }} />
    </div>
  );
}

export function duration(seconds: number): string {
  const d = Math.floor(seconds / 86400);
  const h = Math.floor((seconds % 86400) / 3600);
  const m = Math.floor((seconds % 3600) / 60);
  if (d) return `${d} d ${h} h`;
  if (h) return `${h} h ${m} min`;
  return `${m} min ${seconds % 60} s`;
}

export function kib(bytes: number): string {
  return `${Math.round(bytes / 1024)} KB`;
}

/** Signal strength in words (dBm thresholds as commonly used for WiFi). */
export function signal(rssi: number): string {
  if (rssi >= -55) return 'excellent';
  if (rssi >= -67) return 'good';
  if (rssi >= -75) return 'fair';
  return 'weak';
}

export const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));
