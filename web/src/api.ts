// SPDX-License-Identifier: GPL-3.0-or-later
// Typed client for the REST API of the clock (docs/API.md).

export type SettingType = 'bool' | 'int' | 'str';
export type Value = boolean | number | string;

export interface SchemaItem {
  key: string;
  type: SettingType;
  value?: Value;
  default?: Value;
  min?: number;
  max?: number;
  max_len?: number;
  help: string;
  secret?: boolean;
  set?: boolean;
}

export interface WifiState {
  state: 'off' | 'not set up' | 'connecting' | 'connected';
  ssid: string;
  ip: string;
  host: string;
  rssi: number;
  retries: number;
  reason: number;
  ap: boolean; // setup network open
  ap_ssid: string;
  ap_clients: number;
}

export interface Status {
  name: string;
  version: string;
  board: string;
  face: string;
  uptime: number;
  safe_mode?: { crashes: number }; // present only in safe mode (P5.3)
  display?: { width: number; height: number; hwdim: boolean; hwdim_setting?: boolean; trypwm_setting?: boolean };
  backlight?: { stripe: boolean }; // an LED stripe below the tubes (led2.*)
  time: { local: string; utc: number; source: string };
  wifi: WifiState;
}

export interface SystemInfo {
  version: string;
  idf: string;
  built: string;
  chip: string;
  board: string;
  board_name: string;
  uptime: number;
  reset_reason: number;
  heap: { free: number; minimum: number; largest: number };
  psram?: { total: number; free: number };
  coredump?: { size: number; reason?: string; task?: string; pc?: string; backtrace?: string; elf_sha256?: string };
}

export interface Faces {
  active: string;
  setting: string;
  faces: string[];
  storage?: { mounted: boolean; total: number; used: number };
}

export interface Network {
  ssid: string;
  rssi: number;
  open: boolean;
}

export interface Boards {
  active: string;
  stored: string;
  safe_mode: boolean;
  boards: { id: string; name: string }[];
}

export interface OtaState {
  running: string;
  version: string;
  state: 'valid' | 'pending' | 'unknown';
  other: string;
  other_version: string;
  rollback_possible: boolean;
  rollback_supported: boolean;
  busy: boolean;
}

export interface UpdateState {
  state: 'idle' | 'checking' | 'downloading' | 'restarting';
  running: string;
  variant: string;
  latest: string;
  available: boolean;
  auto_ok: boolean;
  mode: number;
  repo: string;
  checked: number;
  done: number;
  total: number;
  error: string;
}

export class ApiError extends Error {
  constructor(
    message: string,
    readonly status: number,
  ) {
    super(message);
  }
}

async function request<T>(method: string, path: string, body?: unknown): Promise<T> {
  const init: RequestInit = { method, headers: {} };
  if (body !== undefined) {
    init.body = JSON.stringify(body);
    (init.headers as Record<string, string>)['Content-Type'] = 'application/json';
  }
  const res = await fetch(path, init);
  const text = await res.text();
  let data: unknown = undefined;
  try {
    data = text ? JSON.parse(text) : undefined;
  } catch {
    // not JSON (e.g. an error page of a proxy)
  }
  if (!res.ok) {
    const msg = (data as { error?: string } | undefined)?.error ?? `${res.status} ${res.statusText}`;
    throw new ApiError(msg, res.status);
  }
  return data as T;
}

async function requestText(path: string): Promise<string> {
  const res = await fetch(path);
  if (!res.ok) throw new ApiError(`${res.status} ${res.statusText}`, res.status);
  return res.text();
}

export const api = {
  log: () => requestText('/api/log'),
  status: () => request<Status>('GET', '/api/status'),
  system: () => request<SystemInfo>('GET', '/api/system'),
  reboot: (safe = false) => request<{ ok: boolean }>('POST', `/api/system/reboot${safe ? '?safe=1' : ''}`),
  boards: () => request<Boards>('GET', '/api/boards'),
  deleteCoredump: () => request<{ ok: boolean }>('DELETE', '/api/system/coredump'),
  setBoard: (id: string) => request<{ ok: boolean }>('PUT', '/api/board', { id }),
  factoryReset: (faces: boolean) =>
    request<{ ok: boolean }>('POST', '/api/system/factory-reset', { confirm: true, faces }),
  schema: () => request<SchemaItem[]>('GET', '/api/config/schema'),
  patch: (changes: Record<string, Value | null>) =>
    request<Record<string, Value>>('PATCH', '/api/config', changes),
  faces: () => request<Faces>('GET', '/api/faces'),
  deleteFace: (name: string) =>
    request<{ ok: boolean }>('DELETE', `/api/faces/${encodeURIComponent(name)}`),
  formatStorage: () => request<{ ok: boolean }>('POST', '/api/storage/format', { confirm: true }),
  wifi: () => request<WifiState>('GET', '/api/wifi'),
  scan: () => request<Network[]>('GET', '/api/wifi/scan'),
  setWifi: (ssid: string, password: string) =>
    request<{ ok: boolean }>('POST', '/api/wifi', { ssid, password }),
  ota: () => request<OtaState>('GET', '/api/ota'),
  update: () => request<UpdateState>('GET', '/api/update'),
  updateCheck: () => request<{ ok: boolean }>('POST', '/api/update/check'),
  updateInstall: () => request<{ ok: boolean }>('POST', '/api/update/install'),
  timezones: () => request<{ version: string; zones: string[] }>('GET', '/api/timezones'),
};

/**
 * Upload a file with progress (fetch cannot report upload progress). Resolves with the parsed
 * JSON answer, rejects with ApiError.
 */
export function upload<T>(
  method: string,
  path: string,
  file: Blob,
  onProgress: (fraction: number) => void,
): Promise<T> {
  return new Promise((resolve, reject) => {
    const xhr = new XMLHttpRequest();
    xhr.open(method, path);
    xhr.setRequestHeader('Content-Type', 'application/octet-stream');
    xhr.upload.onprogress = (e) => {
      if (e.lengthComputable) onProgress(e.loaded / e.total);
    };
    xhr.onload = () => {
      let data: { error?: string } | undefined;
      try {
        data = xhr.responseText ? JSON.parse(xhr.responseText) : undefined;
      } catch {
        data = undefined;
      }
      if (xhr.status >= 200 && xhr.status < 300) resolve(data as T);
      else reject(new ApiError(data?.error ?? `${xhr.status} ${xhr.statusText}`, xhr.status));
    };
    xhr.onerror = () => reject(new ApiError('connection lost', 0));
    xhr.send(file);
  });
}

export const uploadFace = (name: string, file: Blob, onProgress: (f: number) => void) =>
  upload<{ ok: boolean }>('PUT', `/api/faces/${encodeURIComponent(name)}`, file, onProgress);

export const uploadFirmware = (file: Blob, onProgress: (f: number) => void) =>
  upload<{ ok: boolean; version: string }>('POST', '/api/ota', file, onProgress);

export function errorText(e: unknown): string {
  return e instanceof Error ? e.message : String(e);
}
