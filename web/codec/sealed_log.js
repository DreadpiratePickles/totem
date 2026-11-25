// TOTEM sealed-log codec (companion side). Parses the firmware's signed export, verifies the
// device Ed25519 signature and the BLAKE2b hash chain, and decrypts each record with the OWNER's
// X25519 secret key -- which lives only here, never on the watch.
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
//
// Crypto via libsodium-wrappers so the exact same code runs in Node tests and the browser UI.

import _sodium from 'libsodium-wrappers';

import { concatBytes, bytesEqual } from './hex.js';

export const GENESIS_LABEL = new TextEncoder().encode('TOTEM-sealed-log/v1');
export const ALG_X25519 = 0x01;
const HEADER_LEN = 1 + 32 + 24 + 16;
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

// Full verify + decrypt. Returns { count, verified, sigOk, chainOk, plaintexts }.
//
// Secure by default: the per-record AEAD is a sealed box whose shared secret (and therefore MAC) is
// computable by ANYONE holding the public ownerPub, so a record's MAC proves nothing about
// authorship. Authenticity rests ENTIRELY on the device Ed25519 signature and the BLAKE2b hash
// chain. Therefore this does NOT decrypt or return any plaintext unless BOTH verify -- a caller
// cannot accidentally trust attacker-authored records by reading `plaintexts`. When verified, a
// record that still fails its AEAD (wrong owner key, truncated) throws.
export async function verifyAndDecrypt(bytes, ownerSk, devicePub) {
  const s = await sodium();
  const parsed = parseSignedLog(bytes);
  const sigOk = s.crypto_sign_verify_detached(parsed.signature, parsed.signedRegion, devicePub);
  const chainOk = verifyChain(s, parsed);
  const verified = sigOk && chainOk;
  if (!verified) return { count: parsed.count, verified, sigOk, chainOk, plaintexts: [] };
  const ownerPub = s.crypto_scalarmult_base(ownerSk);
  const plaintexts = parsed.records.map((blob) => decryptRecord(s, blob, ownerSk, ownerPub));
  return { count: parsed.count, verified, sigOk, chainOk, plaintexts };
}
