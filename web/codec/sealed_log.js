// TOTEM sealed-log codec (companion side). Parses the firmware's signed export, verifies the
// device Ed25519 signature and the BLAKE2b hash chain, and decrypts each record with the OWNER's
// secret key -- which lives only here, never on the watch.
//
// Formats are pinned to firmware source:
//   envelope  firmware/core/security/sealed_log.cpp  (exportSignedBlob):
//             "TSL1" || u32LE count || [ u32LE len || blob ]* || chainHead[32] || Ed25519 sig[64]
//             chain:  H0 = BLAKE2b("TOTEM-sealed-log/v1")[0:32];  Hi = BLAKE2b(H{i-1} || blob_i)[0:32]
//             signed: BLAKE2b-free region = magic(4) || count(4) || chainHead(32)
//   record    firmware/core/security/real_sealer.cpp:
//             blob = alg[1] || ephPub[32] || nonce[24] || mac[16] || ciphertext[N],  alg = 0x01
//             shared = X25519(ownerSk, ephPub);  key = BLAKE2b(shared||ephPub||ownerPub)[0:32]
//             nonce  = BLAKE2b(ephPub||ownerPub)[0:24];  AEAD = XChaCha20-Poly1305 (detached)
//             AAD    = alg || ephPub || ownerPub
//   hybrid    firmware/core/security/xwing_sealer.hpp, alg = 0x02: one entry opens a segment, the
//             entries after it are its records.
//             header = alg[1] || 0x01 || u32LE segment || X-Wing ct[1120]
//             record = alg[1] || 0x02 || mac[16] || ciphertext[N]
//             key    = BLAKE2b("TOTEM-segment-key/v1" || ss || header || ownerPub[1216])[0:32]
//             nonce  = u32LE index || 0[20];  AAD = alg || 0x02 || u32LE index || BLAKE2b(header)[0:32]
//
// libsodium-wrappers for everything but X-Wing, which is @noble/post-quantum. The firmware side is
// mlkem-native + Monocypher, so no KEM code is shared. Both run unchanged in Node and the browser.

import { ml_kem768_x25519 as xwing } from '@noble/post-quantum/hybrid.js';
import _sodium from 'libsodium-wrappers';

import { concatBytes, bytesEqual } from './hex.js';

export const GENESIS_LABEL = new TextEncoder().encode('TOTEM-sealed-log/v1');
export const ALG_X25519 = 0x01;
export const ALG_XWING = 0x02;
const HEADER_LEN = 1 + 32 + 24 + 16;
const SEGMENT_KEY_LABEL = new TextEncoder().encode('TOTEM-segment-key/v1');
const KIND_HEADER = 0x01;
const KIND_RECORD = 0x02;
const XWING_CT_LEN = 1120;
const SEGMENT_HEADER_LEN = 2 + 4 + XWING_CT_LEN;
const RECORD_OVERHEAD = 2 + 16;
const MAGIC = Uint8Array.from([0x54, 0x53, 0x4c, 0x31]); // "TSL1"

let readyPromise = null;
export async function sodium() {
  if (!readyPromise) readyPromise = _sodium.ready.then(() => _sodium);
  return readyPromise;
}

function readU32LE(b, o) {
  return (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;
}

// Structural parse only (no crypto). Throws on any malformed/truncated input, never reads OOB.
export function parseSignedLog(bytes) {
  if (bytes.length < 8) throw new Error('sealed log: too short for header');
  for (let i = 0; i < 4; i++) if (bytes[i] !== MAGIC[i]) throw new Error('sealed log: bad magic');
  const count = readU32LE(bytes, 4);
  let off = 8;
  const records = [];
  for (let i = 0; i < count; i++) {
    if (off + 4 > bytes.length) throw new Error('sealed log: truncated record length');
    const len = readU32LE(bytes, off);
    off += 4;
    if (off + len > bytes.length) throw new Error('sealed log: truncated record body');
    records.push(bytes.subarray(off, off + len));
    off += len;
  }
  if (off + 32 + 64 > bytes.length) throw new Error('sealed log: missing chainHead/signature');
  if (off + 32 + 64 !== bytes.length) throw new Error('sealed log: trailing bytes');
  const chainHead = bytes.subarray(off, off + 32);
  const signature = bytes.subarray(off + 32, off + 32 + 64);
  const signedRegion = concatBytes(bytes.subarray(0, 8), chainHead); // magic(4)||count(4)||chainHead(32)
  return { count, records, chainHead, signature, signedRegion };
}

function blake2b(s, input, outLen) {
  return s.crypto_generichash(64, input).subarray(0, outLen);
}

// Recompute the hash chain over the (already-parsed) record blobs and compare to chainHead.
export function verifyChain(s, parsed) {
  let h = blake2b(s, GENESIS_LABEL, 32);
  for (const blob of parsed.records) h = blake2b(s, concatBytes(h, blob), 32);
  return bytesEqual(h, parsed.chainHead);
}

// Decrypt one record blob with the owner secret key. Throws on a MAC failure (tamper/wrong key).
export function decryptRecord(s, blob, ownerSk, ownerPub) {
  if (blob.length < HEADER_LEN) throw new Error('sealed log: record shorter than header');
  if (blob[0] !== ALG_X25519) throw new Error('sealed log: unknown algorithm');
  const ephPub = blob.subarray(1, 33);
  const nonce = blob.subarray(33, 57);
  const mac = blob.subarray(57, 73);
  const cipher = blob.subarray(HEADER_LEN);

  let shared;
  try {
    shared = s.crypto_scalarmult(ownerSk, ephPub); // X25519(ownerSk, ephPub)
  } catch {
    // libsodium rejects a low-order / all-zero-output point before any MAC check; surface it as a
    // clean per-record rejection rather than an opaque unhandled throw.
    throw new Error('sealed log: invalid ephemeral public key');
  }
  const key = blake2b(s, concatBytes(shared, ephPub, ownerPub), 32);
  const aad = concatBytes(blob.subarray(0, 1), ephPub, ownerPub);
  return s.crypto_aead_xchacha20poly1305_ietf_decrypt_detached(null, cipher, mac, aad, nonce, key);
}

const isSegmentHeader = (entry) => entry[0] === ALG_XWING && entry[1] === KIND_HEADER;

function u32LE(v) {
  return Uint8Array.from([v & 0xff, (v >>> 8) & 0xff, (v >>> 16) & 0xff, (v >>> 24) & 0xff]);
}

function segmentKey(s, header, owner) {
  let ss;
  try {
    ss = xwing.decapsulate(header.subarray(6), owner.secretKey);
  } catch {
    throw new Error('sealed log: invalid segment encapsulation'); // low-order X25519 point
  }
  return blake2b(s, concatBytes(SEGMENT_KEY_LABEL, ss, header, owner.publicKey), 32);
}

// Opens every record of a hybrid log with the owner's 32-byte X-Wing seed. All or nothing: an entry
// that is not 0x02, out of place, or does not authenticate at its own position throws.
export function decryptSegments(s, entries, xwingSeed) {
  // keygen() without a seed would quietly make a random key.
  if (!(xwingSeed instanceof Uint8Array) || xwingSeed.length !== 32) {
    throw new Error('sealed log: owner key must be a 32-byte X-Wing seed');
  }
  const owner = xwing.keygen(xwingSeed);
  const plaintexts = [];
  let segments = 0;
  let open = null;
  for (const entry of entries) {
    if (entry.length < 2 || entry[0] !== ALG_XWING) throw new Error('sealed log: unknown algorithm');
    if (entry[1] === KIND_HEADER) {
      if (entry.length !== SEGMENT_HEADER_LEN) throw new Error('sealed log: bad segment header');
      if (readU32LE(entry, 2) !== segments) throw new Error('sealed log: segment out of order');
      segments += 1;
      open = { key: segmentKey(s, entry, owner), hash: blake2b(s, entry, 32), index: 0 };
    } else if (entry[1] === KIND_RECORD) {
      if (!open) throw new Error('sealed log: record before its segment header');
      if (entry.length < RECORD_OVERHEAD) throw new Error('sealed log: record shorter than header');
      const index = u32LE(open.index);
      const nonce = new Uint8Array(24);
      nonce.set(index);
      const aad = concatBytes(entry.subarray(0, 2), index, open.hash);
      plaintexts.push(
        s.crypto_aead_xchacha20poly1305_ietf_decrypt_detached(
          null, entry.subarray(RECORD_OVERHEAD), entry.subarray(2, RECORD_OVERHEAD), aad, nonce, open.key,
        ),
      );
      open.index += 1;
    } else {
      throw new Error('sealed log: unknown entry kind');
    }
  }
  return plaintexts;
}

// Full verify + decrypt. Returns { count, verified, sigOk, chainOk, plaintexts }; count is the number
// of records (a hybrid log also holds segment headers, which are not counted).
//
// `ownerKey` names the profile the owner provisioned the watch with: a Uint8Array is an X25519 secret
// (0x01 records), { xwingSeed } is an X-Wing seed (0x02). The log never chooses: entries of any other
// profile are refused, so an export cannot downgrade the reader.
//
// Secure by default: the per-record AEAD is a sealed box whose shared secret (and therefore MAC) is
// computable by ANYONE holding the public ownerPub, so a record's MAC proves nothing about
// authorship. Authenticity rests ENTIRELY on the device Ed25519 signature and the BLAKE2b hash
// chain. Therefore this does NOT decrypt or return any plaintext unless BOTH verify -- a caller
// cannot accidentally trust attacker-authored records by reading `plaintexts`. When verified, a
// record that still fails its AEAD (wrong owner key, truncated) throws.
export async function verifyAndDecrypt(bytes, ownerKey, devicePub) {
  const s = await sodium();
  const parsed = parseSignedLog(bytes);
  const sigOk = s.crypto_sign_verify_detached(parsed.signature, parsed.signedRegion, devicePub);
  const chainOk = verifyChain(s, parsed);
  const verified = sigOk && chainOk;
  const count = parsed.records.filter((entry) => !isSegmentHeader(entry)).length;
  if (!verified) return { count, verified, sigOk, chainOk, plaintexts: [] };
  if (!(ownerKey instanceof Uint8Array)) {
    const plaintexts = decryptSegments(s, parsed.records, ownerKey.xwingSeed);
    return { count, verified, sigOk, chainOk, plaintexts };
  }
  const ownerPub = s.crypto_scalarmult_base(ownerKey);
  const plaintexts = parsed.records.map((blob) => decryptRecord(s, blob, ownerKey, ownerPub));
  return { count, verified, sigOk, chainOk, plaintexts };
}
