// ferrum::Value wire codec (companion side), byte-compatible with firmware/core/bus/wire_codec.cpp.
//
// JS representation of a Value (so int64 and double stay distinct, which the wire cares about):
//   null/undefined -> null       bigint -> int64        number -> double
//   boolean        -> bool       string -> string       Uint8Array -> bytes
//   plain object   -> map (keys sorted by UTF-8 bytes)  Array -> array
// decode produces the same shapes (int64 -> BigInt, map -> plain object, bytes -> Uint8Array).

const UTF8 = new TextEncoder();
// Strict: ill-formed UTF-8 throws, so the companion rejects the same bytes the firmware rejects
// (rather than silently substituting U+FFFD and diverging).
const UTF8DEC = new TextDecoder('utf-8', { fatal: true });
export const MAX_DEPTH = 32; // matches ferrum::wire::kMaxDepth

const TAG = { NULL: 0, BOOL: 1, INT: 2, DOUBLE: 3, STRING: 4, BYTES: 5, MAP: 6, ARRAY: 7 };

export class WireError extends Error {}

// Compare two keys by their UTF-8 byte sequence, matching std::map<std::string> ordering.
function byteCompare(a, b) {
  const ab = UTF8.encode(a);
  const bb = UTF8.encode(b);
  const n = Math.min(ab.length, bb.length);
  for (let i = 0; i < n; i++) if (ab[i] !== bb[i]) return ab[i] - bb[i];
  return ab.length - bb.length;
}

export class Writer {
  constructor() {
    this._b = [];
  }
  u8(v) { this._b.push(v & 0xff); return this; }
  u32(v) {
    v >>>= 0;
    this._b.push(v & 0xff, (v >>> 8) & 0xff, (v >>> 16) & 0xff, (v >>> 24) & 0xff);
    return this;
  }
  u64(bi) {
    const a = new Uint8Array(8);
    new DataView(a.buffer).setBigUint64(0, BigInt.asUintN(64, BigInt(bi)), true);
    for (const x of a) this._b.push(x);
    return this;
  }
  f64(n) {
    const a = new Uint8Array(8);
    new DataView(a.buffer).setFloat64(0, n, true);
    for (const x of a) this._b.push(x);
    return this;
  }
  str(s) {
    const e = UTF8.encode(s);
    this.u32(e.length);
    for (const x of e) this._b.push(x);
    return this;
  }
  bytes(u8) {
    this.u32(u8.length);
    for (const x of u8) this._b.push(x);
    return this;
  }
  value(v) { encodeValueInto(this, v); return this; }
  finish() { return Uint8Array.from(this._b); }
}

export class Reader {
  constructor(bytes) {
    this.b = bytes;
    this.i = 0;
    this.dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  }
  _need(n) { if (this.i + n > this.b.length) throw new WireError('unexpected end of input'); }
  u8() { this._need(1); return this.b[this.i++]; }
  u32() { this._need(4); const v = this.dv.getUint32(this.i, true); this.i += 4; return v; }
  i64() { this._need(8); const v = this.dv.getBigInt64(this.i, true); this.i += 8; return v; }
  f64() { this._need(8); const v = this.dv.getFloat64(this.i, true); this.i += 8; return v; }
  str() {
    const n = this.u32();
    this._need(n);
    let s;
    try {
      s = UTF8DEC.decode(this.b.subarray(this.i, this.i + n));
    } catch {
      throw new WireError('invalid UTF-8 in string');
    }
    this.i += n;
    return s;
  }
  take(n) { this._need(n); const s = this.b.subarray(this.i, this.i + n); this.i += n; return s; }
  value(depth = 0) { return decodeValueFrom(this, depth); }
  atEnd() { return this.i === this.b.length; }
}

export function encodeValueInto(w, v) {
  if (v === null || v === undefined) { w.u8(TAG.NULL); return; }
  const t = typeof v;
  if (t === 'boolean') { w.u8(TAG.BOOL).u8(v ? 1 : 0); return; }
  if (t === 'bigint') { w.u8(TAG.INT).u64(v); return; }
  if (t === 'number') { w.u8(TAG.DOUBLE).f64(v); return; }
  if (t === 'string') { w.u8(TAG.STRING).str(v); return; }
  if (v instanceof Uint8Array) { w.u8(TAG.BYTES).bytes(v); return; }
  if (Array.isArray(v)) {
    w.u8(TAG.ARRAY).u32(v.length);
    for (const e of v) encodeValueInto(w, e);
    return;
  }
  if (t === 'object') {
    const keys = Object.keys(v).sort(byteCompare);
    w.u8(TAG.MAP).u32(keys.length);
    for (const k of keys) { w.str(k); encodeValueInto(w, v[k]); }
    return;
  }
  throw new WireError('encodeValue: unsupported type ' + t);
}

export function decodeValueFrom(r, depth = 0) {
  if (depth > MAX_DEPTH) throw new WireError('nesting too deep');
  const tag = r.u8();
  switch (tag) {
    case TAG.NULL: return null;
    case TAG.BOOL: return r.u8() !== 0;
    case TAG.INT: return r.i64();
    case TAG.DOUBLE: return r.f64();
    case TAG.STRING: return r.str();
    case TAG.BYTES: return r.take(r.u32()).slice();
    case TAG.MAP: {
      const count = r.u32();
      const obj = {};
      let prevKey = null;
      for (let k = 0; k < count; k++) {
        const key = r.str();
        // Require strictly-increasing keys (canonical form); rejects duplicates and mis-ordering so
        // the firmware and companion never disagree on a non-canonical map.
        if (prevKey !== null && byteCompare(prevKey, key) >= 0) {
          throw new WireError('map keys not strictly increasing');
        }
        prevKey = key;
        const val = decodeValueFrom(r, depth + 1);
        // defineProperty (not obj[key]=) so a key like "__proto__" is stored as a literal own data
        // property instead of invoking the prototype setter -- no prototype manipulation, and the
        // key survives as data exactly as the firmware's std::map keeps it (parity).
        Object.defineProperty(obj, key, { value: val, writable: true, enumerable: true, configurable: true });
      }
      return obj;
    }
    case TAG.ARRAY: {
      const count = r.u32();
      const arr = [];
      for (let k = 0; k < count; k++) arr.push(decodeValueFrom(r, depth + 1));
      return arr;
    }
    default:
      throw new WireError('unknown value tag ' + tag);
  }
}

export function encodeValue(v) {
  return new Writer().value(v).finish();
}

// Whole-buffer decode: throws unless the bytes parse AND nothing trails.
export function decodeValue(bytes) {
  const r = new Reader(bytes);
  const v = decodeValueFrom(r, 0);
  if (!r.atEnd()) throw new WireError('trailing bytes after value');
  return v;
}
