import test from 'node:test';
import assert from 'node:assert/strict';

import * as s from '../codec/settings.js';
import { MockLink } from '../transport/mock_link.js';
import { applyFaceEvent, DEFAULT_FACE } from '../codec/face_config.js';

test('command builders produce the right topic/args', () => {
  // Integer args are BigInt so they serialize as ferrum int64.
  assert.deepEqual(s.armoryEnable(6), { topic: 'armory.enable', args: { submode: 6n } });
  assert.deepEqual(s.armoryDisable(0), { topic: 'armory.disable', args: { submode: 0n } });
  assert.deepEqual(s.armoryEnableAll(), { topic: 'armory.enable_all', args: {} });
  assert.deepEqual(s.captureStart(s.BAND.Ble, 37), { topic: 'capture.start', args: { band: 1n, channel: 37n } });
  assert.deepEqual(s.captureStop(), { topic: 'capture.stop', args: {} });
  assert.deepEqual(s.wellnessSnapshot(), { topic: 'wellness.snapshot', args: {} });
});

test('validation bounds mirror the firmware decoders', () => {
  assert.throws(() => s.armoryEnable(7)); // > TrackerWatch(6)
  assert.throws(() => s.armoryEnable(-1));
  assert.throws(() => s.armoryEnable(1.5));
  assert.throws(() => s.captureStart(3, 6)); // band not Ble|Wifi24
  assert.throws(() => s.captureStart(s.BAND.Wifi24, 70000)); // channel > u16
  assert.doesNotThrow(() => s.armoryEnable(0));
  assert.doesNotThrow(() => s.captureStart(s.BAND.Wifi24, 0));
});

test('SUBMODES ordering matches the firmware Submode enum (TrackerWatch last = 6)', () => {
  assert.equal(s.SUBMODES.length, 7);
  assert.equal(s.SUBMODES[0], 'Watchlist');
  assert.equal(s.SUBMODES[6], 'TrackerWatch');
});

test('MockLink records sent commands and replays events', () => {
  const link = new MockLink();
  const received = [];
  link.onEvent((e) => received.push(e));

  link.send(s.armoryEnable(3));
  link.send(s.captureStart(s.BAND.Ble, 37));
  assert.equal(link.sent.length, 2);
  assert.deepEqual(link.lastSent(), { topic: 'capture.start', args: { band: 1n, channel: 37n } });

  link.deliver({ topic: 'armory.detection', data: { addr: 'x' } });
  assert.equal(received.length, 1);
  assert.equal(received[0].topic, 'armory.detection');

  assert.throws(() => link.send({ args: {} })); // no topic
});

test('a face model updates from events delivered over the link', () => {
  const link = new MockLink();
  let face = { ...DEFAULT_FACE };
  link.onEvent((e) => { face = applyFaceEvent(face, e); });
  link.deliver({ topic: 'time.tick', data: '12:00' });
  link.deliver({ topic: 'power.battery', data: 55 });
  assert.equal(face.timeHHMM, '12:00');
  assert.equal(face.batteryPct, 55);
});
