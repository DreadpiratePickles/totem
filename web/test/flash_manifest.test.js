import test from 'node:test';
import assert from 'node:assert/strict';

import { validateFlashPlan, makeFlashProgress, ManifestError, FLASH_SIZE } from '../codec/flash_manifest.js';

// A realistic ESP32-S3 layout: bootloader @0x0, partition table @0x8000, app @0x10000.
const goodPlan = [
  { name: 'bootloader', offset: 0x0, size: 0x8000 },
  { name: 'partitions', offset: 0x8000, size: 0x1000 },
  { name: 'app', offset: 0x10000, size: 0x180000 },
];

test('accepts a valid layout and returns it sorted by offset', () => {
  const plan = validateFlashPlan([goodPlan[2], goodPlan[0], goodPlan[1]]); // unsorted input
  assert.deepEqual(plan.map((e) => e.name), ['bootloader', 'partitions', 'app']);
});

test('rejects an empty plan', () => {
  assert.throws(() => validateFlashPlan([]), ManifestError);
});

test('rejects a non-sector-aligned offset', () => {
  assert.throws(() => validateFlashPlan([{ name: 'x', offset: 0x10001, size: 16 }]), ManifestError);
});

test('rejects a region that runs off the end of flash', () => {
  assert.throws(
    () => validateFlashPlan([{ name: 'big', offset: FLASH_SIZE - 0x1000, size: 0x2000 }]),
    ManifestError,
  );
});

test('rejects overlapping regions (would clobber the bootloader)', () => {
  assert.throws(
    () => validateFlashPlan([
      { name: 'app', offset: 0x0, size: 0x20000 },
      { name: 'bootloader', offset: 0x10000, size: 0x8000 },
    ]),
    ManifestError,
  );
});

test('rejects a zero or negative size and a negative offset', () => {
  assert.throws(() => validateFlashPlan([{ name: 'z', offset: 0, size: 0 }]), ManifestError);
  assert.throws(() => validateFlashPlan([{ name: 'n', offset: -0x1000, size: 16 }]), ManifestError);
});

test('progress tracks per-region bytes and overall percent, clamped', () => {
  const plan = validateFlashPlan(goodPlan);
  const p = makeFlashProgress(plan);
  assert.equal(p.percent(), 0);
  p.update('bootloader', 0x8000);
  p.update('partitions', 0x1000);
  assert.equal(p.done(), false);
  p.update('app', 0x180000 + 999); // over-report is clamped to the region size
  assert.equal(p.percent(), 100);
  assert.equal(p.done(), true);
  assert.throws(() => p.update('nope', 1), ManifestError);
});
