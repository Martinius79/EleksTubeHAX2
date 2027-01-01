// SPDX-License-Identifier: GPL-3.0-or-later
// Test double for a clock on a Web Serial port: an ESP32 in download mode that speaks the serial
// protocol of the ROM and, once it is loaded, of the flasher stub. It has no auto-reset circuit
// (DTR and RTS do nothing), like the IPSTube. Only as much as esptool-js needs here.

import { createHash } from 'node:crypto';
import { inflateSync } from 'node:zlib';

const MAC = [0x02, 0x00, 0x00, 0xa1, 0xb2, 0xc3]; // locally administered example address
const EFUSE = 0x3ff5a000;
const md5 = (data) => createHash('md5').update(data).digest();

function slip(data) {
  const out = [0xc0];
  for (const b of data) {
    if (b === 0xc0) out.push(0xdb, 0xdc);
    else if (b === 0xdb) out.push(0xdb, 0xdd);
    else out.push(b);
  }
  out.push(0xc0);
  return Uint8Array.from(out);
}

export class FakeClock {
  stub = false;
  baud = 115200;
  dropOnce = new Set(); // flash addresses whose first read loses bytes
  blocksRead = [];
  blocksWritten = [];
  #frame = null;
  #escape = false;
  #read = null; // running READ_FLASH
  #write = null; // running FLASH_DEFL
  #out = null;
  #hostBaud = 0;

  constructor(flash) {
    this.flash = flash;
  }

  // --- Web Serial port
  getInfo() {
    return { usbVendorId: 0x1a86, usbProductId: 0x7523 };
  }
  async open({ baudRate }) {
    if (this.#hostBaud) throw new Error('port is open');
    this.#hostBaud = baudRate;
    this.readable = new ReadableStream({ start: (c) => void (this.#out = c) });
    this.writable = new WritableStream({ write: (chunk) => this.#receive(chunk) });
  }
  async close() {
    if (this.readable.locked || this.writable.locked) throw new Error('streams are locked');
    this.#hostBaud = 0;
    this.#out = null;
  }
  async setSignals() {}

  // --- chip
  #send(data) {
    if (this.#hostBaud === this.baud) this.#out?.enqueue(slip(data));
  }
  #reply(op, value = 0, body = [], status = [0, 0]) {
    const data = Uint8Array.from([...body, ...status]);
    const out = new Uint8Array(8 + data.length);
    const view = new DataView(out.buffer);
    out[0] = 1;
    out[1] = op;
    view.setUint16(2, data.length, true);
    view.setUint32(4, value >>> 0, true);
    out.set(data, 8);
    this.#send(out);
  }
  #receive(chunk) {
    if (this.#hostBaud !== this.baud) return; // noise
    for (const b of chunk) {
      if (b === 0xc0) {
        if (this.#frame?.length) this.#packet(Uint8Array.from(this.#frame));
        this.#frame = [];
      } else if (this.#frame) {
        if (this.#escape) this.#frame.push(b === 0xdc ? 0xc0 : 0xdb);
        else if (b !== 0xdb) this.#frame.push(b);
        this.#escape = !this.#escape && b === 0xdb;
      }
    }
  }
  #sendBlocks() {
    const r = this.#read;
    while (r.sent < r.size && r.sent - r.acked < r.window * r.block) {
      let data = this.flash.subarray(r.at + r.sent, r.at + r.sent + r.block);
      r.sent += r.block;
      if (this.dropOnce.delete(r.at)) data = data.subarray(0, 0xf82);
      this.#send(data);
    }
    if (r.acked >= r.size) {
      this.#read = null;
      this.#send(md5(this.flash.subarray(r.at, r.at + r.size)));
    }
  }
  #packet(p) {
    if (this.#read) {
      if (p.length !== 4) this.#read = null; // no acknowledgement: the stub gives up
      else {
        this.#read.acked = new DataView(p.buffer).getUint32(0, true);
        this.#sendBlocks();
      }
      return;
    }
    if (p[0] !== 0 || p.length < 8) return;
    const op = p[1];
    const body = p.slice(8);
    const arg = (i) => new DataView(body.buffer).getUint32(4 * i, true);
    switch (op) {
      case 0x08: // SYNC: the ROM answers with a value, the stub with 0
        for (let i = 0; i < 8; i++) this.#reply(op, this.stub ? 0 : 0x20120707);
        return;
      case 0x0a: // READ_REG
        this.#reply(op, this.#register(arg(0)));
        return;
      case 0x06: // MEM_END
        this.#reply(op);
        this.stub = true;
        this.#send(new TextEncoder().encode('OHAI'));
        return;
      case 0x0f: {
        // CHANGE_BAUDRATE: the stub needs the current speed to work out its divider
        const [next, now] = [arg(0), arg(1)];
        this.#reply(op);
        this.baud = this.stub && now !== this.baud ? NaN : next;
        return;
      }
      case 0x13: {
        // SPI_FLASH_MD5
        const sum = md5(this.flash.subarray(arg(0), arg(0) + arg(1)));
        this.#reply(op, 0, this.stub ? sum : new TextEncoder().encode(sum.toString('hex')));
        return;
      }
      case 0xd2: // READ_FLASH
        this.#reply(op);
        this.blocksRead.push(arg(0));
        this.#read = { at: arg(0), size: arg(1), block: arg(2), window: arg(3), sent: 0, acked: 0 };
        this.#sendBlocks();
        return;
      case 0x10: // FLASH_DEFL_BEGIN
        this.#write = { at: arg(3), blocks: arg(1), parts: [] };
        this.#reply(op);
        return;
      case 0x11: {
        const w = this.#write;
        w.parts.push(body.slice(16, 16 + arg(0)));
        if (w.parts.length === w.blocks) {
          this.flash.set(inflateSync(Buffer.concat(w.parts)), w.at);
          this.blocksWritten.push(w.at);
        }
        this.#reply(op);
        return;
      }
      case 0x14: // GET_SECURITY_INFO: unknown to the ESP32
        this.#reply(op, 0, [], [1, 5]);
        return;
      default: // registers, RAM and flash set-up
        this.#reply(op);
    }
  }
  #register(addr) {
    if (addr === 0x40001000) return 0x00f01d83; // ESP32
    if (addr === EFUSE + 4) return ((MAC[2] << 24) | (MAC[3] << 16) | (MAC[4] << 8) | MAC[5]) >>> 0;
    if (addr === EFUSE + 8) return (MAC[0] << 8) | MAC[1];
    if (addr === 0x3ff42080) return 0x14400b; // SPI W0: flash id, 1 MB
    return 0;
  }
}
