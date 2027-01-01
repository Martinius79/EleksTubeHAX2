// SPDX-License-Identifier: GPL-3.0-or-later
// Backup and restore cards of the web installer (P5.11). Everything stays in the browser: the
// backup is saved as a file, nothing is uploaded.

import { ESPLoader, Transport } from './vendor/esptool-js/bundle.js';
import { md5 } from './vendor/esptool-js/md5.js';
import {
  backupName,
  imageChip,
  leaveStubRunning,
  macInName,
  readFlash,
  restoreProblem,
  writeFlash,
} from './flash-io.js';

const BAUD = 460800; // 921600 lost bytes on a CH340
const $ = (id) => document.getElementById(id);
let noWarning = false; // a backup was saved, or the user wants to install without one
const warnOnLeave = (e) => e.preventDefault();

function show(card, text, error = false) {
  const out = $(`${card}-status`);
  out.textContent = text;
  out.classList.toggle('error', error);
  out.hidden = !text;
}

function setBusy(busy) {
  for (const id of ['backup', 'restore', 'install']) $(id).inert = busy;
  if (busy) addEventListener('beforeunload', warnOnLeave);
  else removeEventListener('beforeunload', warnOnLeave);
}

function progress(card, verb) {
  const bar = $(`${card}-progress`);
  const start = Date.now();
  bar.hidden = false;
  bar.value = 0;
  return (done, total) => {
    bar.value = done / total;
    const left = Math.round((((Date.now() - start) / done) * (total - done)) / 1000);
    const time = left >= 90 ? `${Math.round(left / 60)} min` : `${left} s`;
    show(card, done < total ? `${verb} ${Math.floor((100 * done) / total)} %, about ${time} left` : 'Checking…');
  };
}

/** Ask for the port, connect and run `job(loader, clock)`; shows errors on `card`. */
async function withClock(card, job) {
  let port;
  try {
    port = await navigator.serial.requestPort();
  } catch {
    return; // nothing chosen
  }
  setBusy(true);
  show(card, 'Connecting…');
  const transport = new Transport(port);
  let connected = false;
  try {
    const loader = new ESPLoader({ transport, baudrate: BAUD });
    await loader.main();
    connected = true;
    const flash = await loader.detectFlashSize();
    if (!flash || !loader.IS_STUB) throw new Error('The flash of this clock cannot be read.');
    await job(loader, {
      chip: loader.chip.CHIP_NAME,
      mac: await loader.chip.readMac(loader),
      size: loader.flashSizeBytes(flash),
    });
  } catch (e) {
    console.error(e);
    const reason = e instanceof Error ? e.message : String(e);
    show(
      card,
      connected
        ? `${reason} Unplug the clock, connect it again and retry.`
        : `No connection to the clock (${reason}). Unplug it, hold its button (BOOT or mode) while you plug it in again, and retry. Close other programs that use the port.`,
      true,
    );
  } finally {
    $(`${card}-progress`).hidden = true;
    await transport.disconnect().catch((e) => console.warn(e));
    setBusy(false);
  }
}

function save(image, name) {
  const url = URL.createObjectURL(new Blob([image], { type: 'application/octet-stream' }));
  const link = document.createElement('a');
  link.href = url;
  link.download = name;
  link.click();
  setTimeout(() => URL.revokeObjectURL(url), 60000);
}

function backup() {
  return withClock('backup', async (loader, { chip, mac, size }) => {
    const image = await readFlash(loader, size, md5, progress('backup', 'Reading'));
    const name = backupName(chip, size, mac);
    save(image, name);
    noWarning = true;
    const note = imageChip(image) === chip ? '' : ' It has no readable bootloader, so this page cannot restore it.';
    show(
      'backup',
      `Backup read and checked. Make sure that ${name} is in your downloads.${note} The clock waits for the installer now: go on below, or unplug it and plug it in again to use it as before.`,
    );
    await leaveStubRunning(loader).catch((e) => console.warn(e)); // the backup itself is fine
  });
}

function restore(file, image) {
  return withClock('restore', async (loader, { chip, mac, size }) => {
    const other = macInName(file.name);
    let problem = restoreProblem(image, chip, size);
    if (!problem && other && other !== mac.replaceAll(':', '').toLowerCase() && !$('restore-other').checked) {
      problem = 'This backup is from another clock. Tick the box for that if you want to write it anyway.';
      $('restore-other-row').hidden = false;
    }
    if (problem) {
      show('restore', `${problem} Nothing was written.`, true);
      await leaveStubRunning(loader).catch((e) => console.warn(e));
      return;
    }
    await writeFlash(loader, image, md5, progress('restore', 'Writing'));
    show('restore', 'Backup restored and checked. Unplug the clock and plug it in again.');
    await loader.after('hard_reset').catch((e) => console.warn(e));
  });
}

/** Ask before an install without a backup; the click goes on to ESP Web Tools afterwards. */
function guardInstall() {
  const dialog = $('no-backup');
  const button = $('install').querySelector('button');
  $('install').addEventListener(
    'click',
    (e) => {
      if (noWarning || !button.contains(e.target)) return;
      e.preventDefault();
      e.stopPropagation();
      dialog.returnValue = '';
      dialog.showModal();
    },
    true,
  );
  // on the buttons, not on "close": choosing a port needs the click of the user
  dialog.addEventListener('click', (e) => {
    const choice = e.target.closest('button')?.value;
    if (!choice) return;
    e.preventDefault();
    dialog.close();
    if (choice === 'backup') {
      $('backup').scrollIntoView();
      $('backup-button').click();
    } else {
      noWarning = true;
      button.click();
    }
  });
  $('clock').addEventListener('change', () => (noWarning = false)); // perhaps another clock
}

function main() {
  if (!('serial' in navigator)) {
    for (const card of ['backup', 'restore']) {
      show(card, 'This browser cannot talk to USB devices. Use Chrome or Edge on a computer.', true);
    }
    return;
  }
  const button = $('restore-button');
  const ready = () => {
    button.disabled = !($('restore-file').files.length && $('restore-sure').checked);
  };
  guardInstall();
  $('backup-button').disabled = false;
  $('backup-button').addEventListener('click', backup);
  $('restore-file').addEventListener('change', () => {
    $('restore-other').checked = false;
    $('restore-other-row').hidden = true;
    show('restore', '');
    ready();
  });
  $('restore-sure').addEventListener('change', ready);
  button.addEventListener('click', async () => {
    const file = $('restore-file').files[0];
    const image = new Uint8Array(await file.arrayBuffer());
    if (!imageChip(image)) {
      show('restore', restoreProblem(image), true);
      return;
    }
    await restore(file, image);
  });
  ready();
}

main();
