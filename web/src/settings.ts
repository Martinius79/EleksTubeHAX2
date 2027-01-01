// SPDX-License-Identifier: GPL-3.0-or-later
// Presentation of the settings: groups, labels and input widgets. The firmware schema
// (/api/config/schema) stays the source of truth for keys, types and limits; settings that are
// not listed here still appear, in the group of their prefix, with a plain input.

export type Widget =
  | { kind: 'auto' }
  | { kind: 'percent' } // 0..255 shown as 0..100 %
  | { kind: 'color' } // 0xRRGGBB
  | { kind: 'minutes' } // minutes after midnight, shown as HH:MM
  | { kind: 'choice'; options: [number, string][] }
  | { kind: 'face' } // name of a clock face
  | { kind: 'timezone' } // IANA name from /api/timezones
  | { kind: 'password' };

export interface Meta {
  label: string;
  widget?: Widget;
  unit?: string;
  advanced?: boolean; // shown only with "Show advanced settings"
  hint?: string; // short explanation below the input
}

export const GROUPS: [prefix: string, title: string][] = [
  ['clock', 'Clock'],
  ['date', 'Date'],
  ['disp', 'Display'],
  ['night', 'Night mode'],
  ['led', 'Backlight'],
  ['led2', 'LED stripe'],
  ['time', 'Time'],
  ['wifi', 'WiFi'],
  ['dev', 'Device'],
  ['api', 'Access'],
  ['menu', 'On-device menu'],
  ['mqtt', 'Home Assistant (MQTT)'],
  ['upd', 'Firmware updates'],
  ['log', 'Log'],
];

const percent: Widget = { kind: 'percent' };
const color: Widget = { kind: 'color' };
const minutes: Widget = { kind: 'minutes' };
const effects: [number, string][] = [
  [0, 'Off'],
  [1, 'Constant'],
  [2, 'Rainbow'],
  [3, 'Pulse'],
  [4, 'Breath'],
  [5, 'Gradient (colour to colour 2)'],
  [6, 'Nixie glow'],
  [7, 'Colour wave (colour and colour 2 move along)'],
  [8, 'Seconds (a light steps from tube to tube)'],
  [9, 'Digit flash (a tube lights up when its digit changes)'],
  [10, 'Candle'],
  [11, 'Sparkle'],
  [12, 'Scanner'],
  [13, 'Duo scanner (colour and colour 2)'],
];

export const META: Record<string, Meta> = {
  'clock.face': { label: 'Clock face', widget: { kind: 'face' } },
  'clock.24h': { label: '24-hour format' },
  'clock.lead0': { label: 'Leading zero of the hour' },
  'clock.digits': {
    label: 'Time on the tubes',
    widget: { kind: 'choice', options: [[0, 'With seconds'], [1, 'HH:MM on the left'], [2, 'HH:MM on the right']] },
  },
  'clock.blink': { label: 'HH:MM: colon blinks' },
  'clock.ampm': { label: 'HH:MM: show AM / PM', hint: 'Only in 12-hour format.' },
  'clock.namems': { label: 'Show face name after a change', unit: 'ms', advanced: true },
  'date.mode': {
    label: 'Show the date',
    widget: { kind: 'choice', options: [[0, 'Off'], [1, 'Alternating with the time'], [2, 'Only the date']] },
  },
  'date.format': {
    label: 'Format',
    widget: { kind: 'choice', options: [[0, 'Day month year'], [1, 'Month day year'], [2, 'Year month day']] },
  },
  'date.every': { label: 'Alternating: once in', unit: 's' },
  'date.secs': { label: 'Alternating: show it for', unit: 's', hint: 'At most half of the time above.' },
  'disp.bright': { label: 'Brightness', widget: percent },
  'disp.on': { label: 'Displays on' },
  'disp.hwdim': {
    label: 'Dim with the panel backlight (hardware)',
    hint: 'Brightness does not change? Some IPSTubes lack the Q1 transistor - switch this off to dim by scaling the pixels.',
  },
  'night.on': { label: 'Night mode' },
  'night.start': { label: 'From', widget: minutes },
  'night.end': { label: 'Until', widget: minutes },
  'night.bright': { label: 'Display brightness at night', widget: percent },
  'night.led': { label: 'Backlight brightness at night', widget: percent },
  'night.mode': {
    label: 'Backlight effect at night',
    widget: { kind: 'choice', options: [[-1, 'As by day'], ...effects] },
  },
  'led.mode': {
    label: 'Effect',
    widget: { kind: 'choice', options: effects },
  },
  'led.color': { label: 'Colour', widget: color },
  'led.color2': { label: 'Colour 2 (gradient, colour wave, duo scanner)', widget: color },
  'led.speed': { label: 'Effect speed', unit: '%' },
  'led.rev': { label: 'Reverse direction' },
  'led.chime': { label: 'Hour chime: a rainbow runs across at every full hour' },
  'led.bright': { label: 'Brightness', widget: percent },
  'led.last': { label: 'Effect the power button brings back (0: none)', advanced: true },
  'led.count': {
    label: 'Number of LEDs (0: board default)',
    hint: 'For an added LED stripe, e.g. 34 on an IPSTube. Applies after a restart.',
    advanced: true,
  },
  'led2.mode': {
    label: 'Effect',
    widget: { kind: 'choice', options: [[-1, 'As the tubes'], ...effects] },
    hint: 'Colours and speed below apply to an effect of its own.',
  },
  'led2.bright': {
    label: 'Brightness relative to the tubes',
    widget: percent,
    hint: 'The night brightness dims both.',
  },
  'led2.color': { label: 'Colour', widget: color },
  'led2.color2': { label: 'Colour 2 (gradient, colour wave, duo scanner)', widget: color },
  'led2.speed': { label: 'Effect speed', unit: '%' },
  'led2.rev': { label: 'Run against the direction of the tubes' },
  'led2.last': { label: 'Effect the power button brings back (0: none)', advanced: true },
  'time.tz': { label: 'Time zone', widget: { kind: 'timezone' } },
  'time.ntp_on': { label: 'Set the time from the internet (NTP)' },
  'time.ntp': { label: 'NTP server' },
  'time.ntp2': { label: 'Second NTP server', advanced: true },
  'time.ntp3': { label: 'Third NTP server', advanced: true },
  'time.ntp_min': { label: 'Sync interval', unit: 'min', advanced: true },
  'time.ntp_dhcp': { label: 'Also use the NTP server of the router', advanced: true },
  'wifi.on': { label: 'WiFi enabled' },
  'wifi.ssid': { label: 'Network', advanced: true },
  'wifi.pass': { label: 'Password', widget: { kind: 'password' }, advanced: true },
  'wifi.ap': {
    label: 'Setup network',
    widget: {
      kind: 'choice',
      options: [
        [1, 'When needed (no connection)'],
        [2, 'Always'],
        [0, 'Never'],
      ],
    },
    advanced: true,
  },
  'wifi.appass': { label: 'Setup network password (8+ characters)', widget: { kind: 'password' }, advanced: true },
  'dev.name': { label: 'Device name (also the network name)' },
  'api.pass': { label: 'Password for this page and the API', widget: { kind: 'password' } },
  'menu.style': {
    label: 'Menu style',
    widget: {
      kind: 'choice',
      options: [
        [1, 'Tiles'],
        [0, 'Scrolling text'],
      ],
    },
    advanced: true,
  },
  'menu.color': { label: 'Text colour', widget: color, advanced: true },
  'menu.dim': { label: 'Hint colour', widget: color, advanced: true },
  'menu.edit': { label: 'Colour while editing', widget: color, advanced: true },
  'menu.blink': { label: 'Blink period while editing', unit: 'ms', advanced: true },
  'menu.timeout': { label: 'Close after inactivity', unit: 's', advanced: true },
  'mqtt.on': { label: 'Connect to an MQTT broker' },
  'mqtt.url': {
    label: 'Broker (host, mqtt://host or mqtts://host:port)',
    hint: 'The address of the broker in your network, e.g. homeassistant.local. The name core-mosquitto only works inside Home Assistant.',
  },
  'mqtt.user': { label: 'User name' },
  'mqtt.pass': { label: 'Password', widget: { kind: 'password' } },
  'mqtt.base': { label: 'Topic base', advanced: true },
  'mqtt.disc': { label: 'Home Assistant discovery prefix (empty: none)', advanced: true },
  'upd.mode': {
    label: 'Online updates',
    widget: {
      kind: 'choice',
      options: [
        [0, 'Only when I ask'],
        [1, 'Check daily'],
        [2, 'Check daily, install at night'],
      ],
    },
  },
  'log.syslog': {
    label: 'Syslog server (host or host:port, empty: off)',
    hint: 'Sends every log line over UDP, also the last ones before a crash. The text is not encrypted.',
    advanced: true,
  },
  'upd.repo': { label: 'Release source (GitHub owner/name or URL)', advanced: true },
};

export function groupOf(key: string): string {
  return key.split('.', 1)[0];
}

export function metaOf(key: string, help: string): Meta {
  return META[key] ?? { label: help || key, advanced: true };
}

// --- value conversion ------------------------------------------------------------------------

export const toPercent = (v: number) => Math.round((v * 100) / 255);
export const fromPercent = (p: number) => Math.round((p * 255) / 100);

export const toHexColor = (v: number) => '#' + v.toString(16).padStart(6, '0');
export const fromHexColor = (s: string) => parseInt(s.slice(1), 16);

export const toClock = (m: number) =>
  `${String(Math.floor(m / 60)).padStart(2, '0')}:${String(m % 60).padStart(2, '0')}`;
export function fromClock(s: string): number {
  const [h, m] = s.split(':').map(Number);
  return h * 60 + m;
}

/** "nixie-glow_135x240.etf" -> {name: "nixie-glow", size: "135x240"} */
export function parseFaceFile(file: string): { name: string; size?: string } | undefined {
  const m = /^([a-z0-9-]{1,31})(?:_(\d+x\d+))?\.etf$/i.exec(file);
  return m ? { name: m[1].toLowerCase(), size: m[2] } : undefined;
}

/** Group IANA zone names by their region ("Europe/Berlin" -> "Europe"); others under "Other". */
export function zonesByRegion(zones: string[]): [string, string[]][] {
  const map = new Map<string, string[]>();
  for (const z of zones) {
    const region = z.includes('/') ? z.slice(0, z.indexOf('/')) : 'Other';
    if (!map.has(region)) map.set(region, []);
    map.get(region)!.push(z);
  }
  return [...map.entries()].sort(([a], [b]) => a.localeCompare(b));
}
