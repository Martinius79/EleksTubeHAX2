// SPDX-License-Identifier: GPL-3.0-or-later
// Web installer page (P5.4): fills the clock list from clocks.json and firmware/index.json
// (written by tools/flasher_site.py) and points the ESP Web Tools button at the manifest of the
// chosen clock: its board manifest (image plus an NVS image that selects the board profile, P5.4c)
// or else the manifest of its image variant.

const $ = (id) => document.getElementById(id);

function showError(text) {
  $('error').textContent = text;
  $('error').hidden = false;
}

async function json(url) {
  const res = await fetch(url, { cache: 'no-cache' });
  if (!res.ok) throw new Error(`${url}: ${res.status}`);
  return res.json();
}

async function main() {
  let clocks, firmware;
  try {
    [clocks, firmware] = await Promise.all([json('clocks.json'), json('firmware/index.json')]);
  } catch (e) {
    showError(`No firmware published yet (${e.message}).`);
    return;
  }
  const variants = new Map(firmware.variants.map((v) => [v.variant, v]));
  const boards = new Map((firmware.boards || []).map((b) => [b.board, b]));
  const select = $('clock');
  select.textContent = '';
  clocks.clocks.forEach((c, i) => {
    const opt = document.createElement('option');
    const ready = c.supported && variants.has(c.variant);
    opt.value = ready ? String(i) : '';
    opt.textContent = ready ? c.name : `${c.name} – not supported yet`;
    opt.disabled = !ready;
    select.append(opt);
  });
  const first = [...select.options].find((o) => !o.disabled);
  if (!first) {
    showError('This release has no image for a supported clock.');
    return;
  }
  select.value = first.value;
  select.disabled = false;

  /** What to do before connecting to a clock that does not go into download mode by itself. */
  function showNote(note) {
    $('connect').hidden = !note;
    if (!note) return;
    $('connect').textContent = note.text;
    if (note.link) {
      const a = document.createElement('a');
      a.href = note.link;
      a.textContent = note.label;
      $('connect').append(' ', a);
    }
  }

  function choose() {
    const c = clocks.clocks[Number(select.value)];
    const v = variants.get(c.variant);
    const b = c.board && boards.get(c.board);
    $('button').setAttribute('manifest', `firmware/${(b || v).manifest}`);
    $('info').textContent =
      `Firmware ${firmware.version} · image ${v.variant} (${v.chip})` +
      (b ? ` · board ${c.board}` : '');
    showNote(clocks.notes[c.connect]);
    $('install').hidden = false;
  }
  select.addEventListener('change', choose);
  choose();
}

main();
