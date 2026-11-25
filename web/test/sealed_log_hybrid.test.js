import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';

import { ml_kem768_x25519 as xwing } from '@noble/post-quantum/hybrid.js';

import {
  ALG_X25519, ALG_XWING, GENESIS_LABEL, decryptSegments, parseSignedLog, sodium, verifyAndDecrypt,
} from '../codec/sealed_log.js';
import { bytesToHex, concatBytes, hexToBytes } from '../codec/hex.js';

const here = dirname(fileURLToPath(import.meta.url));
const fx = join(here, '..', 'fixtures');
const manifest = JSON.parse(readFileSync(join(fx, 'manifest.json'), 'utf8'));
const golden = manifest.hybridLog;
const blob = new Uint8Array(readFileSync(join(fx, golden.file)));
const classical = new Uint8Array(readFileSync(join(fx, manifest.sealedLog.file)));
const owner = { xwingSeed: hexToBytes(manifest.ownerXWingSeedHex) };
const devicePub = hexToBytes(manifest.devicePubHex);

const u32 = (v) => Uint8Array.from([v & 255, (v >>> 8) & 255, (v >>> 16) & 255, (v >>> 24) & 255]);
const entriesOf = () => parseSignedLog(blob).records.map((r) => r.slice());

// A correctly chained and signed export of `entries`, so only the sealing layer can object.
async function resign(entries) {
  const s = await sodium();
  const h = (b) => s.crypto_generichash(64, b).subarray(0, 32);
  let chain = h(GENESIS_LABEL);
  const body = [];
  for (const e of entries) {
    chain = h(concatBytes(chain, e));
    body.push(u32(e.length), e);
  }
  const head = concatBytes(Uint8Array.from([0x54, 0x53, 0x4c, 0x31]), u32(entries.length));
  const key = s.crypto_sign_seed_keypair(hexToBytes(manifest.deviceSeedHex)).privateKey;
  const sig = s.crypto_sign_detached(concatBytes(head, chain), key);
  return concatBytes(head, ...body, chain, sig);
}
const open = async (entries, key = owner) => verifyAndDecrypt(await resign(entries), key, devicePub);

// Layout of the fixture: header, 3 records, header, 2 records.
const H0 = 0;
const H1 = 4;

test('X-Wing here matches draft-connolly-cfrg-xwing-kem-11', () => {
  const file = join(here, '..', '..', 'firmware', 'tests', 'vectors', 'xwing_draft11.txt');
  const cases = [];
  for (const line of readFileSync(file, 'utf8').split('\n')) {
    const [name, value] = line.split(' = ');
    if (name === 'seed') cases.push({});
    if (value) cases.at(-1)[name] = hexToBytes(value);
  }
  assert.equal(cases.length, 3);
  for (const c of cases) {
    const { publicKey, secretKey } = xwing.keygen(c.sk);
    assert.deepEqual(publicKey, c.pk);
    assert.deepEqual(xwing.decapsulate(c.ct, secretKey), c.ss);
    const enc = xwing.encapsulate(c.pk, c.eseed);
    assert.deepEqual(enc.cipherText, c.ct);
    assert.deepEqual(enc.sharedSecret, c.ss);
  }
});

// The interop proof: mlkem-native + Monocypher sealed this, noble + libsodium opens it.
test('opens the firmware hybrid log', async () => {
  const r = await verifyAndDecrypt(blob, owner, devicePub);
  assert.equal(r.verified, true);
  assert.equal(r.count, golden.count);
  assert.deepEqual(r.plaintexts.map(bytesToHex), golden.plaintexts);
});

test('the fixture has the documented sizes', () => {
  const entries = entriesOf();
  assert.equal(entries.length, golden.count + golden.segments);
  assert.equal(entries[H0].length, 1126);
  assert.deepEqual([...entries[H1].subarray(0, 6)], [ALG_XWING, 1, 1, 0, 0, 0]);
  assert.equal(entries[1].length, 18 + golden.plaintexts[0].length / 2);
  assert.equal(hexToBytes(manifest.ownerXWingPubHex).length, 1216);
  assert.deepEqual(xwing.keygen(owner.xwingSeed).publicKey, hexToBytes(manifest.ownerXWingPubHex));
});

test('the re-signing helper round-trips', async () => {
  assert.deepEqual((await open(entriesOf())).plaintexts.map(bytesToHex), golden.plaintexts);
  assert.deepEqual(await resign(entriesOf()), blob);
});

test('a tampered header is refused even with a valid chain and signature', async () => {
  for (const at of [0, 1, 2, 5, 6, 600, 6 + 1087, 6 + 1088, 6 + 1119]) {
    const e = entriesOf();
    e[H0][at] ^= 1;
    await assert.rejects(() => open(e), `byte ${at}`);
  }
});

test('a tampered or shortened record is refused', async () => {
  for (const at of [0, 1, 2, 17, 18]) {
    const e = entriesOf();
    e[2][at] ^= 1;
    await assert.rejects(() => open(e), `byte ${at}`);
  }
  for (const n of [0, 1, 2, 17, 18]) {
    const e = entriesOf();
    e[2] = e[2].subarray(0, n);
    await assert.rejects(() => open(e), `length ${n}`);
  }
});

test('records cannot move within or between segments', async () => {
  const arrangements = {
    reordered: [0, 2, 1, 3, 4, 5, 6],
    swappedBetweenSegments: [0, 5, 2, 3, 4, 1, 6],
    headersSwapped: [4, 1, 2, 3, 0, 5, 6],
    segmentsSwapped: [4, 5, 6, 0, 1, 2, 3],
    duplicated: [0, 1, 1, 2, 3, 4, 5, 6],
    deletedFirst: [0, 2, 3, 4, 5, 6],
    segmentDropped: [4, 5, 6],
    headerless: [1, 2, 3],
    recordsMerged: [0, 1, 2, 3, 5, 6],
  };
  const good = entriesOf();
  for (const [name, order] of Object.entries(arrangements)) {
    await assert.rejects(() => open(order.map((i) => good[i])), undefined, name);
  }
});

test('a truncated export is refused by the signature and yields no plaintext', async () => {
  const e = entriesOf();
  e.pop();
  const forged = await resign(e);
  forged.set(blob.subarray(blob.length - 64), forged.length - 64); // attacker has no device key
  const r = await verifyAndDecrypt(forged, owner, devicePub);
  assert.equal(r.verified, false);
  assert.deepEqual(r.plaintexts, []);
  for (let n = 0; n < blob.length; n += 97) {
    await assert.rejects(() => verifyAndDecrypt(blob.subarray(0, n), owner, devicePub), `length ${n}`);
  }
});

test('the wrong owner seed is refused', async () => {
  const wrong = owner.xwingSeed.slice();
  wrong[0] ^= 1;
  await assert.rejects(() => verifyAndDecrypt(blob, { xwingSeed: wrong }, devicePub));
  await assert.rejects(() => verifyAndDecrypt(blob, { xwingSeed: wrong.subarray(1) }, devicePub), /32-byte/);
  await assert.rejects(() => verifyAndDecrypt(blob, {}, devicePub), /32-byte/);
});

test('the owner key decides the profile, not the log', async () => {
  // The same 32 bytes under the other profile's label, both ways round.
  await assert.rejects(() => verifyAndDecrypt(blob, owner.xwingSeed, devicePub));
  const x25519AsSeed = { xwingSeed: hexToBytes(manifest.ownerSkHex) };
  await assert.rejects(() => verifyAndDecrypt(classical, x25519AsSeed, devicePub), /unknown algorithm/);
});

test('an algorithm byte downgraded to 0x01 is refused', async () => {
  for (const which of [[H0], [1], [0, 1, 2, 3, 4, 5, 6]]) {
    const e = entriesOf();
    for (const i of which) e[i][0] = ALG_X25519;
    await assert.rejects(() => open(e), /unknown algorithm/);
    await assert.rejects(() => open(e, owner.xwingSeed));
  }
  // A classical record spliced into a hybrid log, and the reverse.
  const old = parseSignedLog(classical).records[0];
  await assert.rejects(() => open([...entriesOf(), old]), /unknown algorithm/);
  await assert.rejects(() => open([old, ...entriesOf()], hexToBytes(manifest.ownerSkHex)));
});

test('a low-order X25519 half in the encapsulation is refused', async () => {
  for (const first of [0, 1]) {
    const e = entriesOf();
    e[H0].fill(0, 6 + 1088);
    e[H0][6 + 1088] = first;
    await assert.rejects(() => open(e), /invalid segment encapsulation/);
  }
});

test('an unknown entry kind is refused', async () => {
  const s = await sodium();
  const e = entriesOf();
  e[1][1] = 3;
  assert.throws(() => decryptSegments(s, e, owner.xwingSeed), /unknown entry kind/);
});
