// SPDX-License-Identifier: GPL-3.0-or-later
// Full flash backup and restore over esptool-js (P5.11). No page code here: `loader` is a
// connected ESPLoader with its stub running, `md5` returns the digest of a Uint8Array as bytes.

export const BLOCK = 0x10000;
const TRIES = 3;
const IMAGE_MAGIC = 0xe9;
const CMD_CHANGE_BAUD = 0x0f;
// chip_id of the bootloader image header -> name as in esptool-js, and where the bootloader starts
const CHIPS = [
  { offset: 0x1000, id: 0, name: 'ESP32' },
  { offset: 0x1000, id: 2, name: 'ESP32-S2' },
  { offset: 0x0, id: 9, name: 'ESP32-S3' },
  { offset: 0x0, id: 5, name: 'ESP32-C3' },
];

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const hex = (bytes) => Array.from(bytes, (b) => b.toString(16).padStart(2, '0')).join('');

/** Chip a full flash image belongs to, from its bootloader; null if there is none. */
export function imageChip(image) {
  const chip = CHIPS.find(
    ({ offset, id }) =>
      image.length >= offset + 16 &&
      image[offset] === IMAGE_MAGIC &&
      (image[offset + 12] | (image[offset + 13] << 8)) === id,
  );
  return chip ? chip.name : null;
}

/** File name of a backup: chip, flash size, MAC address and day. */
export function backupName(chip, size, mac, date = new Date()) {
  const day = [date.getFullYear(), date.getMonth() + 1, date.getDate()]
    .map((n) => String(n).padStart(2, '0'))
    .join('-');
  return `clock-backup_${chip.toLowerCase()}_${size / 0x100000}MB_${mac.replaceAll(':', '').toLowerCase()}_${day}.bin`;
}

/** MAC address (12 hex digits) in the file name of a backup, null if it has none. */
export function macInName(name) {
  const m = /_([0-9a-f]{12})_/i.exec(name);
  return m ? m[1].toLowerCase() : null;
}

/** Why `image` must not be written to this clock; null if it fits. */
export function restoreProblem(image, chip, size) {
  const from = imageChip(image);
  if (!from) return 'This file is no full backup of a clock (no bootloader found).';
  if (from !== chip) return `This backup is from an ${from}, but the clock has an ${chip}.`;
  if (image.length !== size) {
    return `This backup has ${image.length / 0x100000} MB, but the flash of the clock has ${size / 0x100000} MB.`;
  }
  return null;
}

/** Run `step`, again after a transfer error if the clock still answers. */
async function retry(loader, step, reading, pause) {
  for (let i = 1; ; i++) {
    try {
      return await step();
    } catch (e) {
      if (i >= TRIES) throw e;
      // a frame that is no valid acknowledgement ends a read that the stub is still sending
      if (reading) await loader.transport.write(new Uint8Array([0]));
      await sleep(pause);
      await loader.transport.drainInput();
      if (!(await loader.isResponsive())) throw e;
    }
  }
}

/**
 * Read the whole flash. Erased blocks are recognised by their checksum and not transferred; the
 * result is compared with the checksum of the whole flash.
 */
export async function readFlash(loader, size, md5, progress = () => {}, pause = 300) {
  const image = new Uint8Array(size).fill(0xff);
  const erased = hex(md5(image.subarray(0, BLOCK)));
  for (let at = 0; at < size; at += BLOCK) {
    const sum = await retry(loader, () => loader.flashMd5sum(at, BLOCK), false, pause);
    if (sum !== erased) {
      image.set(await retry(loader, () => loader.readFlash(at, BLOCK), true, pause), at);
    }
    progress(at + BLOCK, size);
  }
  if ((await loader.flashMd5sum(0, size)) !== hex(md5(image))) {
    throw new Error('The checksum of the backup is wrong.');
  }
  return image;
}

/** Write a full image; blocks that are already right are skipped. Returns the blocks written. */
export async function writeFlash(loader, image, md5, progress = () => {}, pause = 300) {
  let written = 0;
  for (let at = 0; at < image.length; at += BLOCK) {
    const data = image.slice(at, at + BLOCK);
    const sum = await retry(loader, () => loader.flashMd5sum(at, BLOCK), false, pause);
    if (sum !== hex(md5(data))) {
      const options = {
        fileArray: [{ data, address: at }],
        flashMode: 'keep',
        flashFreq: 'keep',
        flashSize: 'keep',
        eraseAll: false,
        compress: true,
      };
      await retry(loader, () => loader.writeFlash(options), false, pause);
      written++;
    }
    progress(at + BLOCK, image.length);
  }
  if ((await loader.flashMd5sum(0, image.length)) !== hex(md5(image))) {
    throw new Error('The checksum of the clock is wrong after writing.');
  }
  return written;
}

/**
 * Put the stub back to the speed every tool starts with and leave it running. Clocks without an
 * auto-reset circuit stay reachable this way: the installer finds the stub, nobody has to hold
 * the button again.
 */
export async function leaveStubRunning(loader) {
  const now = loader.baudrate;
  const start = loader.romBaudrate;
  if (now === start) return;
  const args = new Uint8Array(8);
  const view = new DataView(args.buffer);
  view.setUint32(0, start, true);
  view.setUint32(4, now, true); // the stub derives its clock from the current speed
  await loader.command(CMD_CHANGE_BAUD, args);
  await sleep(50);
  await loader.transport.changeBaudrate(start, loader.serialOptions);
  loader.baudrate = start;
}
