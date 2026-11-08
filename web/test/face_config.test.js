import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';

import { gridCells, barFillPx, layoutFace, applyFaceEvent, DEFAULT_FACE } from '../codec/face_config.js';

const fx = join(dirname(fileURLToPath(import.meta.url)), '..', 'fixtures');
const golden = JSON.parse(readFileSync(join(fx, 'layout.json'), 'utf8'));

test('gridCells matches firmware golden coordinates for every case', () => {
  for (const g of golden.gridCells) {
    const cells = gridCells(g.screenW, g.margin, g.gap, g.cols);
    assert.deepEqual(cells, g.cells, JSON.stringify(g));
  }
});

test('barFillPx matches firmware golden fills (incl round-half-up and the safe cases)', () => {
  for (const b of golden.barFillPx) {
    assert.equal(barFillPx(b.value, b.max, b.trackPx), b.fill, JSON.stringify(b));
  }
});

test('gridCells returns empty for cols <= 0', () => {
  assert.deepEqual(gridCells(480, 16, 8, 0), []);
  assert.deepEqual(gridCells(480, 16, 8, -2), []);
});

test('layoutFace places complications on the equal-width grid', () => {
  const placed = layoutFace(['time', 'battery', 'profile'], { screenW: 480, margin: 16, gap: 8, y: 10, h: 40 });
  assert.equal(placed.length, 3);
  assert.deepEqual(placed[0], { id: 'time', x: 16, y: 10, w: 144, h: 40 });
  assert.equal(placed[2].x, 320); // matches the 3-col golden
  assert.ok(placed.every((p) => p.w === 144));
});

test('applyFaceEvent binds only the four topics, type-checked, leaving others unchanged', () => {
  let m = { ...DEFAULT_FACE };
  m = applyFaceEvent(m, { topic: 'time.tick', data: '07:42' });
  m = applyFaceEvent(m, { topic: 'power.profile', data: 'Expedition' });
  m = applyFaceEvent(m, { topic: 'power.battery', data: 83 });
  m = applyFaceEvent(m, { topic: 'power.hours', data: 36 });
  assert.deepEqual(m, { timeHHMM: '07:42', batteryPct: 83, profileName: 'Expedition', hoursLeft: 36 });

  // Unknown topic and type mismatches are ignored.
  const before = { ...m };
  m = applyFaceEvent(m, { topic: 'armory.detection', data: 'x' });
  m = applyFaceEvent(m, { topic: 'power.battery', data: 'not-an-int' });
  m = applyFaceEvent(m, { topic: 'time.tick', data: 123 });
  assert.deepEqual(m, before);
});
