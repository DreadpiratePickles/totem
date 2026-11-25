import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';

import { verifyAndDecrypt, parseSignedLog, decryptRecord, sodium } from '../codec/sealed_log.js';
import { hexToBytes, bytesToHex } from '../codec/hex.js';

const fx = join(dirname(fileURLToPath(import.meta.url)), '..', 'fixtures');
const manifest = JSON.parse(readFileSync(join(fx, 'manifest.json'), 'utf8'));
const blob = new Uint8Array(readFileSync(join(fx, manifest.sealedLog.file)));
const ownerSk = hexToBytes(manifest.ownerSkHex);
const devicePub = hexToBytes(manifest.devicePubHex);

// The headline parity test: the companion (libsodium) must open what the firmware (Monocypher)
// sealed, proving X25519 + BLAKE2b + XChaCha20-Poly1305 + Ed25519 are byte-compatible across stacks.
test('decrypts the firmware sealed log to the known plaintexts; sig + chain verify', async () => {
  const r = await verifyAndDecrypt(blob, ownerSk, devicePub);
  assert.equal(r.count, manifest.sealedLog.count);
  assert.equal(r.sigOk, true, 'Ed25519 signature should verify');
  assert.equal(r.chainOk, true, 'BLAKE2b hash chain should match');
  assert.equal(r.verified, true);
  assert.deepEqual(r.plaintexts.map(bytesToHex), manifest.sealedLog.plaintexts);
});

test('a tampered ciphertext breaks the chain and yields NO plaintext (secure by default)', async () => {
  const bad = blob.slice();
  // First record body starts at offset 8 (header) + 4 (its length field); its ciphertext begins
  // after alg(1)+ephPub(32)+nonce(24)+mac(16) = 73 bytes in. Tampering it changes the record blob, so the
  // recomputed hash chain no longer matches chainHead.
  bad[8 + 4 + 73] ^= 0x01;
  const r = await verifyAndDecrypt(bad, ownerSk, devicePub);
  assert.equal(r.chainOk, false);
  assert.equal(r.verified, false);
  assert.deepEqual(r.plaintexts, []); // not decrypted: unverified log is never trusted
});

test('a tampered chainHead fails the signature and yields NO plaintext', async () => {
  const bad = blob.slice();
  bad[bad.length - 64 - 1] ^= 0x01; // last byte of chainHead, just before the 64-byte signature
  const r = await verifyAndDecrypt(bad, ownerSk, devicePub);
  assert.equal(r.sigOk, false);
  assert.equal(r.verified, false);
  assert.deepEqual(r.plaintexts, []);
});

test('the wrong owner key does not decrypt', async () => {
  const wrong = ownerSk.slice();
  // Flip a middle byte: X25519 clamping clears the low bits of byte 0 and masks byte 31, so a flip
  // there would be erased and still decrypt. A middle byte changes the scalar for real.
  wrong[16] ^= 0x01;
  await assert.rejects(() => verifyAndDecrypt(blob, wrong, devicePub));
});

test('parseSignedLog rejects bad magic and truncation without reading out of bounds', () => {
  assert.throws(() => parseSignedLog(Uint8Array.from([0, 1, 2, 3, 4, 5, 6, 7])));
  assert.throws(() => parseSignedLog(blob.subarray(0, 10)));
});

test('a record with an unknown algorithm byte is refused', async () => {
  const s = await sodium();
  const record = parseSignedLog(blob).records[0].slice();
  const ownerPub = s.crypto_scalarmult_base(ownerSk);
  assert.ok(decryptRecord(s, record, ownerSk, ownerPub));
  record[0] = 0x7f;
  assert.throws(() => decryptRecord(s, record, ownerSk, ownerPub), /unknown algorithm/);
});

test('bytes after the signature are rejected', () => {
  const longer = new Uint8Array(blob.length + 1);
  longer.set(blob);
  assert.throws(() => parseSignedLog(longer), /trailing/);
});
