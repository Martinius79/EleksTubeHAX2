// SPDX-License-Identifier: GPL-3.0-or-later
// Backup and restore (P5.11) with the real esptool-js against a simulated clock.

import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import test from 'node:test';

import { FakeClock } from './fake-clock.js';
import {
  BLOCK,
  backupName,
  imageChip,
  leaveStubRunning,
  macInName,
  readFlash,
  restoreProblem,
  writeFlash,
} from './flash-io.js';
import { ESPLoader, Transport } from './node_modules/esptool-js/bundle.js';
import { md5 } from './node_modules/esptool-js/lib/md5.js';
// the version inside ESP Web Tools, which installs the firmware after a backup
import * as installer from './node_modules/esp-web-tools/node_modules/esptool-js/bundle.js';

const MB = 0x100000;
const terminal = { clean() {}, write() {}, writeLine() {} };

/** 1 MB flash of an ESP32 clock: bootloader, some data and mostly erased blocks. */
function makeFlash(seed = 1) {
  const flash = new Uint8Array(MB).fill(0xff);
  let x = seed;
  for (const [from, to] of [[0x1000, 0x7000], [0x10000, 0x2c000], [0x90000, 0x90010]]) {
    for (let i = from; i < to; i++) flash[i] = (x = (x * 1103515245 + 12345) & 0x7fffffff) >> 16;
  }
  flash[0x1000] = 0xe9;
  flash[0x100c] = flash[0x100d] = 0;
  return flash;
}

async function connect(clock, lib = { ESPLoader, Transport }, baudrate = 460800) {
  const transport = new lib.Transport(clock);
  const loader = new lib.ESPLoader({ transport, baudrate, terminal });
  await loader.main();
  return loader;
}

test('md5 of the library', () => {
  const data = makeFlash().subarray(0, 70000);
  assert.deepEqual(Buffer.from(md5(data)), createHash('md5').update(data).digest());
});

test('backup reads the whole flash, skips erased blocks and repeats a broken read', async () => {
  const clock = new FakeClock(makeFlash());
  clock.dropOnce.add(0x10000);
  const loader = await connect(clock);
  assert.equal(loader.chip.CHIP_NAME, 'ESP32');
  assert.equal(await loader.chip.readMac(loader), '02:00:00:a1:b2:c3');
  assert.equal(loader.flashSizeBytes(await loader.detectFlashSize()), MB);
  assert.equal(clock.baud, 460800);

  const seen = [];
  const image = await readFlash(loader, MB, md5, (done) => seen.push(done), 20);
  assert.deepEqual(Buffer.from(image), Buffer.from(clock.flash));
  assert.deepEqual(clock.blocksRead, [0, 0x10000, 0x10000, 0x20000, 0x90000]);
  assert.equal(seen.length, MB / BLOCK);
  assert.equal(seen.at(-1), MB);
  await loader.transport.disconnect();
});

test('the installer finds the clock after a backup without a new reset', async () => {
  const clock = new FakeClock(makeFlash());
  const loader = await connect(clock);
  await leaveStubRunning(loader);
  assert.equal(clock.baud, 115200);
  await loader.transport.disconnect();

  const next = await connect(clock, installer, 115200);
  assert.equal(next.chip.CHIP_NAME, 'ESP32');
  assert.equal(next.IS_STUB, true);
  assert.equal(await next.flashMd5sum(0, MB), createHash('md5').update(clock.flash).digest('hex'));
  await next.transport.disconnect();
});

test('restore writes only what differs', async () => {
  const image = makeFlash();
  const clock = new FakeClock(makeFlash(7));
  clock.flash.fill(0x55, 0x50000, 0x50100); // has to be erased again
  const loader = await connect(clock);
  assert.equal(await writeFlash(loader, image, md5, () => {}, 20), 5);
  assert.deepEqual(Buffer.from(clock.flash), Buffer.from(image));
  assert.deepEqual(clock.blocksWritten, [0, 0x10000, 0x20000, 0x50000, 0x90000]);
  assert.equal(await writeFlash(loader, image, md5, () => {}, 20), 0);
  await loader.transport.disconnect();
});

test('a clock that is gone ends the backup with an error', async () => {
  const clock = new FakeClock(makeFlash());
  const loader = await connect(clock);
  loader.flashMd5sum = async () => {
    clock.baud = NaN; // no answer any more
    throw new Error('timeout');
  };
  await assert.rejects(readFlash(loader, MB, md5, () => {}, 20), /timeout/);
  await loader.transport.disconnect();
});

test('chip of an image', () => {
  const image = (offset, id) => {
    const data = new Uint8Array(0x2000).fill(0xff);
    data[offset] = 0xe9;
    data[offset + 12] = id;
    data[offset + 13] = 0;
    return data;
  };
  assert.equal(imageChip(image(0x1000, 0)), 'ESP32');
  assert.equal(imageChip(image(0x1000, 2)), 'ESP32-S2');
  assert.equal(imageChip(image(0, 9)), 'ESP32-S3');
  assert.equal(imageChip(image(0, 5)), 'ESP32-C3');
  assert.equal(imageChip(image(0, 0)), null); // an app image, not a whole flash
  assert.equal(imageChip(new Uint8Array(10)), null);
});

test('a backup that does not fit is refused', () => {
  const image = makeFlash();
  assert.equal(restoreProblem(image, 'ESP32', MB), null);
  assert.match(restoreProblem(image, 'ESP32-S3', MB), /from an ESP32, but the clock has an ESP32-S3/);
  assert.match(restoreProblem(image, 'ESP32', 8 * MB), /has 1 MB, but the flash of the clock has 8 MB/);
  assert.match(restoreProblem(new Uint8Array(MB), 'ESP32', MB), /no full backup/);
});

test('file names', () => {
  const name = backupName('ESP32-S3', 8 * MB, '02:00:00:A1:B2:C3', new Date(2027, 0, 5));
  assert.equal(name, 'clock-backup_esp32-s3_8MB_020000a1b2c3_2027-01-05.bin');
  assert.equal(macInName(name), '020000a1b2c3');
  assert.equal(macInName(name.replace('.bin', ' (1).bin')), '020000a1b2c3');
  assert.equal(macInName('my-backup.bin'), null);
});
