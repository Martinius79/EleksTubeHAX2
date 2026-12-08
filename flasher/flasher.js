// SPDX-License-Identifier: GPL-3.0-or-later
// Web installer page (P5.4): fills the clock list from clocks.json and firmware/index.json
// (written by tools/flasher_site.py) and points the ESP Web Tools button at the manifest of the
// chosen clock's image variant.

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
  const select = $('clock');
  select.textContent = '';
  for (const c of clocks.clocks) {
    const opt = document.createElement('option');
    const ready = c.supported && variants.has(c.variant);
    opt.value = ready ? c.variant : '';
    opt.textContent = ready ? c.name : `${c.name} – not supported yet`;
    opt.disabled = !ready;
    select.append(opt);
  }
  const first = [...select.options].find((o) => !o.disabled);
  if (!first) {
    showError('This release has no image for a supported clock.');
    return;
  }
  select.value = first.value;
  select.disabled = false;

  function choose() {
    const v = variants.get(select.value);
    $('button').setAttribute('manifest', `firmware/${v.manifest}`);
    $('info').textContent = `Firmware ${firmware.version} · image ${v.variant} (${v.chip})`;
    $('install').hidden = false;
  }
  select.addEventListener('change', choose);
  choose();
}

main();
