// SPDX-License-Identifier: GPL-3.0-or-later
// Unit tests for the pure helpers (run with `npm test`, Node's test runner).
import assert from 'node:assert/strict';
import { test } from 'node:test';
import {
  fromClock,
  fromHexColor,
  fromPercent,
  groupOf,
  metaOf,
  parseFaceFile,
  zonesByRegion,
  toClock,
  toHexColor,
  toPercent,
} from './settings.ts';

test('percent round trip stays on the 0..255 scale', () => {
  assert.equal(toPercent(255), 100);
  assert.equal(toPercent(0), 0);
  assert.equal(toPercent(51), 20);
  assert.equal(fromPercent(20), 51);
  for (let p = 0; p <= 100; p++) assert.equal(toPercent(fromPercent(p)), p);
});

test('colours', () => {
  assert.equal(toHexColor(0xffa030), '#ffa030');
  assert.equal(toHexColor(0x0000ff), '#0000ff');
  assert.equal(fromHexColor('#ff6000'), 0xff6000);
});

test('minutes after midnight', () => {
  assert.equal(toClock(1390), '23:10');
  assert.equal(toClock(482), '08:02');
  assert.equal(fromClock('23:10'), 1390);
  assert.equal(fromClock('00:00'), 0);
});

test('groups and labels', () => {
  assert.equal(groupOf('night.start'), 'night');
  assert.equal(metaOf('disp.bright', 'Display brightness').label, 'Brightness');
  const unknown = metaOf('new.thing', 'Some new setting');
  assert.equal(unknown.label, 'Some new setting');
  assert.equal(unknown.advanced, true);
});

test('the stripe knows every effect of the tubes and "as the tubes"', () => {
  const options = (key: string) => {
    const w = metaOf(key, '').widget;
    return w?.kind === 'choice' ? w.options.map(([v]) => v) : [];
  };
  assert.deepEqual(options('led.mode'), [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13]);
  assert.deepEqual(options('led2.mode'), [-1, ...options('led.mode')]);
  assert.deepEqual(options('night.mode'), options('led2.mode'));
  assert.equal(groupOf('led2.mode'), 'led2');
});

test('face file names', () => {
  assert.deepEqual(parseFaceFile('nixie-glow_135x240.etf'), { name: 'nixie-glow', size: '135x240' });
  assert.deepEqual(parseFaceFile('My-Face.etf'), { name: 'my-face', size: undefined });
  assert.equal(parseFaceFile('face.png'), undefined);
  assert.equal(parseFaceFile('bad name_135x240.etf'), undefined);
});

test('time zones grouped by region', () => {
  const g = zonesByRegion(['Europe/Berlin', 'America/New_York', 'UTC', 'Europe/Paris', 'America/Argentina/Salta']);
  assert.deepEqual(g, [
    ['America', ['America/New_York', 'America/Argentina/Salta']],
    ['Europe', ['Europe/Berlin', 'Europe/Paris']],
    ['Other', ['UTC']],
  ]);
});
