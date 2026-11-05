import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';

import { encodeValue, decodeValue, WireError } from '../codec/value.js';
import {
  encodeCommand, decodeCommand, encodeEvent, decodeEvent, frameMessage, FrameReader, TIER, SOURCE,
} from '../codec/frame.js';
import { WireError as WE } from '../codec/value.js';
import { hexToBytes, bytesToHex } from '../codec/hex.js';

const fx = join(dirname(fileURLToPath(import.meta.url)), '..', 'fixtures');
const golden = JSON.parse(readFileSync(join(fx, 'bus.json'), 'utf8'));

// Each case: the JS Value and the firmware's golden hex encoding of it.
const CASES = {
  null: null,
  boolTrue: true,
  boolFalse: false,
  intSix: 6n,
  intNeg: -123456789012345n,
  intMax: 9223372036854775807n,
  double: 3.141592653589793,
  string: 'tracker',
  bytes: Uint8Array.of(0xde, 0xad),
  array: [true, 2n, 'x'],
  map: { submode: 6n, name: 'tracker' },
};

test('encodeValue reproduces the firmware golden bytes for every kind', () => {
  for (const [name, value] of Object.entries(CASES)) {
    assert.equal(bytesToHex(encodeValue(value)), golden.values[name], name);
  }
});

test('decodeValue of the firmware golden bytes yields the expected JS value', () => {
  for (const [name, value] of Object.entries(CASES)) {
    assert.deepEqual(decodeValue(hexToBytes(golden.values[name])), value, name);
  }
});

test('Command matches the firmware golden and round-trips', () => {
  const cmd = { action: 'armory.enable', args: { submode: 3n }, tier: TIER.T1, nonce: 0xabcdef01, source: SOURCE.Local };
  assert.equal(bytesToHex(encodeCommand(cmd)), golden.command);
  assert.deepEqual(decodeCommand(hexToBytes(golden.command)), cmd);
});

test('Event matches the firmware golden and round-trips', () => {
  const ev = { topic: 'capture.exported', data: { linktype: 256n, bytes: 41n } };
  assert.equal(bytesToHex(encodeEvent(ev)), golden.event);
  assert.deepEqual(decodeEvent(hexToBytes(golden.event)), ev);
});

test('map encoding is insertion-order independent (keys sorted)', () => {
  assert.equal(bytesToHex(encodeValue({ name: 'tracker', submode: 6n })),
               bytesToHex(encodeValue({ submode: 6n, name: 'tracker' })));
});

test('decode rejects malformed input without hanging or overreading', () => {
  assert.throws(() => decodeValue(new Uint8Array()), WireError);
  assert.throws(() => decodeValue(Uint8Array.of(9)), WireError); // unknown tag
  assert.throws(() => decodeValue(Uint8Array.of(2, 0, 0)), WireError); // int truncated
  assert.throws(() => decodeValue(Uint8Array.of(4, 0xff, 0xff, 0xff, 0xff)), WireError); // huge string len
  assert.throws(() => decodeValue(Uint8Array.of(6, 1, 0, 0, 0)), WireError); // map claims 1 entry
  // trailing byte after a valid value
  const v = encodeValue(1n);
  assert.throws(() => decodeValue(Uint8Array.of(...v, 0)), WireError);
});

test('decodeCommand rejects an out-of-range tier/source', () => {
  const bytes = encodeCommand({ action: 'x', args: null, tier: TIER.T1, source: SOURCE.Local });
  const badTier = bytes.slice();
  badTier[5] = 9; // tier byte after u32 action-len(4) + "x"(1)
  assert.throws(() => decodeCommand(badTier), WireError);
});

test('decode rejects non-canonical maps (duplicate or mis-ordered keys), matching firmware', () => {
  const val = (n) => Uint8Array.of(2, n, 0, 0, 0, 0, 0, 0, 0); // int64 n
  const key = (c) => Uint8Array.of(1, 0, 0, 0, c.charCodeAt(0)); // 1-char string
  const map = (...entries) => {
    const body = [6, entries.length, 0, 0, 0];
    for (const [k, v] of entries) body.push(...key(k), ...v);
    return Uint8Array.from(body);
  };
  // "a" twice -> would be first-wins (C++) vs last-wins (JS); both must reject.
  assert.throws(() => decodeValue(map(['a', val(1)], ['a', val(2)])), WE);
  // "b" before "a": out of order.
  assert.throws(() => decodeValue(map(['b', val(1)], ['a', val(2)])), WE);
  // sorted + unique is accepted.
  assert.deepEqual(decodeValue(map(['a', val(1)], ['b', val(2)])), { a: 1n, b: 2n });
});

test('a __proto__ map key is stored as literal data, not prototype manipulation', () => {
  const keyBytes = new TextEncoder().encode('__proto__');
  // map{count 1}: key "__proto__" (keys are raw u32-len strings, NOT tagged) -> int 7
  const bytes = Uint8Array.from([
    6, 1, 0, 0, 0,
    keyBytes.length, 0, 0, 0, ...keyBytes,
    2, 7, 0, 0, 0, 0, 0, 0, 0,
  ]);
  const obj = decodeValue(bytes);
  // Prototype is untouched (no pollution), and the key is an OWN data property holding 7n.
  assert.equal(Object.getPrototypeOf(obj), Object.prototype);
  assert.equal(Object.getOwnPropertyDescriptor(obj, '__proto__').value, 7n);
});

test('decode rejects invalid UTF-8 in a string, matching firmware', () => {
  assert.throws(() => decodeValue(Uint8Array.of(4, 2, 0, 0, 0, 0xff, 0xfe)), WE);
  assert.deepEqual(decodeValue(Uint8Array.of(4, 2, 0, 0, 0, 0xc3, 0xa9)), 'é'); // valid U+00E9
});

test('FrameReader rejects a length prefix beyond the cap instead of buffering forever', () => {
  const small = new FrameReader(16); // tiny cap for the test
  assert.throws(() => small.push(Uint8Array.of(0xff, 0xff, 0xff, 0xff)), WE);
});

test('stream framing: FrameReader reassembles across arbitrary chunk splits', () => {
  const a = frameMessage(encodeEvent({ topic: 'time.tick', data: '07:42' }));
  const b = frameMessage(encodeEvent({ topic: 'power.battery', data: 83n }));
  const stream = Uint8Array.of(...a, ...b);

  const fr = new FrameReader();
  const got = [];
  // Feed one byte at a time to prove the length-prefix reassembly.
  for (const byte of stream) got.push(...fr.push(Uint8Array.of(byte)));
  assert.equal(got.length, 2);
  assert.deepEqual(decodeEvent(got[0]), { topic: 'time.tick', data: '07:42' });
  assert.deepEqual(decodeEvent(got[1]), { topic: 'power.battery', data: 83n });
});
