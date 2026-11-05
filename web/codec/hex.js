// Small byte helpers shared by the codec modules. No dependencies, browser + Node safe.

export function hexToBytes(hex) {
  if (hex.length % 2 !== 0) throw new Error('hex: odd length');
  // Strict: validate every character up front. parseInt('1g',16) would silently return 1 (it stops
  // at the first bad char), so reject any non-[0-9a-fA-F] rather than mis-parsing.
  if (hex.length && !/^[0-9a-fA-F]+$/.test(hex)) throw new Error('hex: non-hex digit');
  const out = new Uint8Array(hex.length / 2);
  for (let i = 0; i < out.length; i++) {
    out[i] = parseInt(hex.substr(i * 2, 2), 16);
  }
  return out;
}

export function bytesToHex(bytes) {
  let s = '';
  for (const b of bytes) s += b.toString(16).padStart(2, '0');
  return s;
}

export function concatBytes(...arrays) {
  let total = 0;
  for (const a of arrays) total += a.length;
  const out = new Uint8Array(total);
  let off = 0;
  for (const a of arrays) {
    out.set(a, off);
    off += a.length;
  }
  return out;
}

// Constant-time-ish equality (length-independent short-circuit only on length).
export function bytesEqual(a, b) {
  if (a.length !== b.length) return false;
  let diff = 0;
  for (let i = 0; i < a.length; i++) diff |= a[i] ^ b[i];
  return diff === 0;
}
