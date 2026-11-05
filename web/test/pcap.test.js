import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';

import { parsePcap } from '../codec/pcap.js';
import { bytesToHex } from '../codec/hex.js';

const fx = join(dirname(fileURLToPath(import.meta.url)), '..', 'fixtures');
const manifest = JSON.parse(readFileSync(join(fx, 'manifest.json'), 'utf8'));

for (const key of ['ble', 'wifi']) {
  test(`parses the firmware ${key} pcap to its known linktype and packets`, () => {
    const spec = manifest[key];
    const bytes = new Uint8Array(readFileSync(join(fx, spec.file)));
    const p = parsePcap(bytes);
    assert.equal(p.endian, 'le');
    assert.equal(p.linktype, spec.linktype);
    assert.equal(p.records.length, spec.packets.length);
    p.records.forEach((rec, i) => {
      assert.equal(bytesToHex(rec.data), spec.packets[i].dataHex);
      assert.equal(rec.tsSec * 1000000 + rec.tsUsec, spec.packets[i].tsUs);
    });
  });
}

test('rejects bad magic and truncation without reading out of bounds', () => {
  assert.throws(() => parsePcap(new Uint8Array(24))); // all-zero magic
  assert.throws(() => parsePcap(new Uint8Array(10))); // short global header
  const good = new Uint8Array(readFileSync(join(fx, 'ble.pcap')));
  assert.throws(() => parsePcap(good.subarray(0, 24 + 16 + 1))); // record body truncated
});
