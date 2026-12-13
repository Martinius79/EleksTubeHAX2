// SPDX-License-Identifier: GPL-3.0-or-later
// All settings, generated from /api/config/schema; changes are sent together with "Save".

import { useMemo, useState } from 'preact/hooks';
import { api, errorText, type SchemaItem, type Value } from '../api';
import {
  fromClock,
  fromHexColor,
  fromPercent,
  GROUPS,
  groupOf,
  metaOf,
  toClock,
  zonesByRegion,
  toHexColor,
  toPercent,
} from '../settings';
import { Message, useLoad } from '../util';

type Changes = Record<string, Value | null>;

function Field({
  item,
  value,
  faces,
  zones,
  onChange,
}: {
  item: SchemaItem;
  value: Value | null | undefined;
  faces: string[];
  zones: string[];
  onChange: (v: Value | null) => void;
}) {
  const meta = metaOf(item.key, item.help);
  const w = meta.widget ?? { kind: 'auto' };
  const id = `f-${item.key}`;
  const num = (e: Event) => Number((e.target as HTMLInputElement).value);
  const str = (e: Event) => (e.target as HTMLInputElement).value;
  let input;
  if (w.kind === 'password') {
    input = (
      <span class="row">
        <input
          id={id}
          type="password"
          autocomplete="new-password"
          maxLength={item.max_len}
          placeholder={item.set ? '(set - type to change)' : '(not set)'}
          value={typeof value === 'string' ? value : ''}
          onInput={(e) => onChange(str(e))}
        />
        {item.set && (
          <button type="button" class="small" onClick={() => onChange(null)} title="Remove the password">
            Remove
          </button>
        )}
      </span>
    );
  } else if (item.type === 'bool') {
    input = (
      <input id={id} type="checkbox" checked={value === true} onChange={(e) => onChange((e.target as HTMLInputElement).checked)} />
    );
  } else if (w.kind === 'percent') {
    const p = toPercent(Number(value));
    input = (
      <span class="row">
        <input id={id} type="range" min={0} max={100} step={1} value={p} onInput={(e) => onChange(fromPercent(num(e)))} />
        <output>{p} %</output>
      </span>
    );
  } else if (w.kind === 'color') {
    input = <input id={id} type="color" value={toHexColor(Number(value))} onInput={(e) => onChange(fromHexColor(str(e)))} />;
  } else if (w.kind === 'minutes') {
    input = <input id={id} type="time" value={toClock(Number(value))} onInput={(e) => str(e) && onChange(fromClock(str(e)))} />;
  } else if (w.kind === 'choice') {
    input = (
      <select id={id} value={String(value)} onChange={(e) => onChange(num(e))}>
        {w.options.map(([v, label]) => (
          <option value={v} key={v}>
            {label}
          </option>
        ))}
      </select>
    );
  } else if (w.kind === 'face') {
    const names = faces.includes(String(value)) ? faces : [String(value), ...faces];
    input = (
      <select id={id} value={String(value)} onChange={(e) => onChange(str(e))}>
        {names.map((n) => (
          <option value={n} key={n}>
            {n}
          </option>
        ))}
      </select>
    );
  } else if (w.kind === 'timezone') {
    const browser = Intl.DateTimeFormat().resolvedOptions().timeZone;
    const known = zones.includes(String(value));
    input = (
      <span class="stack">
        <select id={id} value={String(value)} onChange={(e) => onChange(str(e))}>
          {!known && <option value={String(value)}>{String(value)}</option>}
          {zonesByRegion(zones).map(([region, list]) => (
            <optgroup label={region} key={region}>
              {list.map((z) => (
                <option value={z} key={z}>
                  {z.slice(z.indexOf('/') + 1).replace(/_/g, ' ')}
                </option>
              ))}
            </optgroup>
          ))}
        </select>
        {browser && browser !== value && zones.includes(browser) && (
          <button type="button" class="small" onClick={() => onChange(browser)}>
            Use this device's zone ({browser})
          </button>
        )}
      </span>
    );
  } else if (item.type === 'int') {
    input = (
      <span class="row">
        <input id={id} type="number" min={item.min} max={item.max} step={1} value={Number(value)} onInput={(e) => onChange(num(e))} />
        {meta.unit && <small>{meta.unit}</small>}
      </span>
    );
  } else {
    input = <input id={id} type="text" maxLength={item.max_len} value={String(value ?? '')} onInput={(e) => onChange(str(e))} />;
  }
  return (
    <div class="field">
      <label for={id} title={`${item.key} - ${item.help}`}>
        {meta.label}
      </label>
      {input}
      {meta.hint && <small class="hint">{meta.hint}</small>}
    </div>
  );
}

export function SettingsPage() {
  const schema = useLoad(api.schema);
  const faces = useLoad(api.faces);
  const zones = useLoad(api.timezones);
  const status = useLoad(api.status);
  const [changes, setChanges] = useState<Changes>({});
  const [advanced, setAdvanced] = useState(false);
  const [msg, setMsg] = useState<{ kind: 'ok' | 'error'; text: string }>();
  const [saving, setSaving] = useState(false);

  const groups = useMemo(() => {
    const items = schema.data ?? [];
    const known = GROUPS.map(([p]) => p);
    const extra = [...new Set(items.map((i) => groupOf(i.key)))].filter((p) => !known.includes(p));
    return [...GROUPS, ...extra.map((p): [string, string] => [p, p])]
      .map(([prefix, title]) => ({
        title,
        items: items.filter(
          (i) =>
            groupOf(i.key) === prefix &&
            (advanced || !metaOf(i.key, i.help).advanced) &&
            // without hardware dimming (no PWM pin) the switch changes nothing
            !(i.key === 'disp.hwdim' && status.data?.display?.hwdim_setting === false) &&
            !(i.key === 'disp.trypwm' && status.data?.display?.trypwm_setting === false) &&
            // the LED stripe is an extra of a few clocks
            !(prefix === 'led2' && !status.data?.backlight?.stripe),
        ),
      }))
      .filter((g) => g.items.length);
  }, [schema.data, advanced, status.data]);

  const dirty = Object.keys(changes).length > 0;

  async function save() {
    setSaving(true);
    setMsg(undefined);
    try {
      await api.patch(changes);
      setChanges({});
      setMsg({ kind: 'ok', text: 'Saved.' });
      schema.reload();
    } catch (e) {
      setMsg({ kind: 'error', text: errorText(e) });
    } finally {
      setSaving(false);
    }
  }

  if (schema.error) return <Message kind="error">{schema.error}</Message>;
  if (!schema.data) return <p>Loading…</p>;

  return (
    <form
      onSubmit={(e) => {
        e.preventDefault();
        save();
      }}
    >
      <p class="row">
        <label>
          <input type="checkbox" checked={advanced} onChange={(e) => setAdvanced((e.target as HTMLInputElement).checked)} />{' '}
          Show advanced settings
        </label>
      </p>
      {groups.map((g) => (
        <section class="card" key={g.title}>
          <h2>{g.title}</h2>
          {g.items.map((item) => (
            <Field
              key={item.key}
              item={item}
              faces={faces.data?.faces ?? []}
              zones={zones.data?.zones ?? []}
              value={item.key in changes ? changes[item.key] : item.value}
              onChange={(v) => {
                const next = { ...changes };
                if (item.secret ? v === '' : v === item.value) delete next[item.key];
                else next[item.key] = v;
                setChanges(next);
              }}
            />
          ))}
        </section>
      ))}
      <div class="bar">
        <button type="submit" class="primary" disabled={!dirty || saving}>
          {saving ? 'Saving…' : 'Save'}
        </button>
        <button type="button" disabled={!dirty || saving} onClick={() => setChanges({})}>
          Undo changes
        </button>
        {msg && <Message kind={msg.kind}>{msg.text}</Message>}
      </div>
    </form>
  );
}
