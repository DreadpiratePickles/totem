// Command / Event wire codec + stream framing, byte-compatible with firmware/core/bus/wire_codec.cpp.
//
//   Command = u32 action-len + action || u8 tier || u32 nonce LE || u8 source || Value(args)
//   Event   = u32 topic-len  + topic  || Value(data)
// Stream framing (for a byte-stream link like Web Serial): each message is u32 LE length + payload.

import { Writer, Reader, WireError } from './value.js';

export const TIER = Object.freeze({ T0: 0, T1: 1, T2: 2, T3: 3 });
export const SOURCE = Object.freeze({ Local: 0, External: 1, Confirmed: 2 });

// { action, args, tier=T3, nonce=0, source=Local } -> bytes. Defaults match the firmware's
// fail-closed tier but Local source (the companion is the device owner's trusted console).
export function encodeCommand(cmd) {
  const { action, args = null, tier = TIER.T3, nonce = 0, source = SOURCE.Local } = cmd;
  if (typeof action !== 'string') throw new WireError('command needs a string action');
  return new Writer().str(action).u8(tier).u32(nonce).u8(source).value(args).finish();
}

export function decodeCommand(bytes) {
  const r = new Reader(bytes);
  const action = r.str();
  const tier = r.u8();
  const nonce = r.u32();
  const source = r.u8();
  if (tier > TIER.T3) throw new WireError('bad tier ' + tier);
  if (source > SOURCE.Confirmed) throw new WireError('bad source ' + source);
  const args = r.value(0);
  if (!r.atEnd()) throw new WireError('trailing bytes after command');
  return { action, args, tier, nonce, source };
}

export function encodeEvent(ev) {
  const { topic, data = null } = ev;
  if (typeof topic !== 'string') throw new WireError('event needs a string topic');
  return new Writer().str(topic).value(data).finish();
}

export function decodeEvent(bytes) {
  const r = new Reader(bytes);
  const topic = r.str();
  const data = r.value(0);
  if (!r.atEnd()) throw new WireError('trailing bytes after event');
  return { topic, data };
}

// --- Stream framing: u32 LE length prefix per message ---

export function frameMessage(payload) {
  const out = new Uint8Array(4 + payload.length);
  new DataView(out.buffer).setUint32(0, payload.length, true);
  out.set(payload, 4);
  return out;
}

// 16 MiB: comfortably above the largest real message (a full pcap pull is bounded by the watch's
// ~8 MB PSRAM) and far below what would let a rogue peer exhaust the tab.
export const MAX_FRAME = 16 * 1024 * 1024;

// Accumulates bytes from a stream and yields complete payloads as they arrive. A length prefix
// larger than MAX_FRAME is rejected immediately (throws) instead of buffering forever: the stream
// is desynced and the caller should drop the link, not wait for gigabytes that never come.
//
// Uses a growable buffer with a consumed-offset (doubling on growth, compacting when the consumed
// prefix is large), so feeding the stream in N tiny chunks is amortized O(total bytes) -- NOT the
// O(n^2) of recopying the whole accumulator on every chunk. Memory stays ~2x the in-flight bytes,
// itself bounded by MAX_FRAME.
export class FrameReader {
  constructor(maxFrame = MAX_FRAME) {
    this._buf = new Uint8Array(256);
    this._start = 0; // first unconsumed byte
    this._end = 0; // one past the last valid byte
    this._max = maxFrame;
  }
  _ensure(extra) {
    if (this._end + extra <= this._buf.length) return;
    // Reclaim the consumed prefix first; it often makes room without growing.
    if (this._start > 0) {
      this._buf.copyWithin(0, this._start, this._end);
      this._end -= this._start;
      this._start = 0;
      if (this._end + extra <= this._buf.length) return;
    }
    let cap = this._buf.length * 2;
    while (cap < this._end + extra) cap *= 2;
    const grown = new Uint8Array(cap);
    grown.set(this._buf.subarray(0, this._end), 0);
    this._buf = grown;
  }
  push(chunk) {
    this._ensure(chunk.length);
    this._buf.set(chunk, this._end);
    this._end += chunk.length;
    const out = [];
    for (;;) {
      const avail = this._end - this._start;
      if (avail < 4) break;
      const len = new DataView(this._buf.buffer, this._buf.byteOffset + this._start, 4).getUint32(0, true);
      if (len > this._max) throw new WireError(`frame length ${len} exceeds max ${this._max}`);
      if (avail < 4 + len) break;
      out.push(this._buf.slice(this._start + 4, this._start + 4 + len));
      this._start += 4 + len;
    }
    // Compact once the buffer is fully drained, so steady state keeps _start small.
    if (this._start === this._end) this._start = this._end = 0;
    return out;
  }
}
