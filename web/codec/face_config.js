// Watch-face layout + presentation model (companion side), ported to byte-for-byte parity with the
// firmware so the editor previews a face at the SAME coordinates the watch will draw it.
//
// Layout math mirrors firmware/core/ui/layout.cpp EXACTLY (integer semantics matter):
//   gridCells: w = trunc((screenW - 2*margin - (cols-1)*gap) / cols), clamped >= 0; x = margin+i*(w+gap)
//   barFillPx: round-half-up(value/max * trackPx), clamped [0, trackPx]; max==0 or trackPx<=0 -> 0
// Event binding mirrors firmware/core/ui/watch_face.cpp (WatchFace::onEvent): topic -> field,
// type-checked, unknown topics / type mismatches ignored. Pinned by web/fixtures/layout.json.

// Equal-width grid. `trunc` (not floor) matches C++ integer division toward zero for the degenerate
// negative-numerator case.
export function gridCells(screenW, margin, gap, cols) {
  const cells = [];
  if (cols <= 0) return cells;
  let w = Math.trunc((screenW - 2 * margin - (cols - 1) * gap) / cols);
  if (w < 0) w = 0;
  for (let i = 0; i < cols; i++) cells.push({ x: margin + i * (w + gap), w });
  return cells;
}

export function barFillPx(value, max, trackPx) {
  if (max === 0 || trackPx <= 0) return 0;
  if (value >= max) return trackPx;
  const px = (value / max) * trackPx;
  let fill = Math.floor(px + 0.5);
  if (fill < 0) fill = 0;
  if (fill > trackPx) fill = trackPx;
  return fill;
}

// The face presentation model (mirrors firmware FaceModel defaults).
export const DEFAULT_FACE = Object.freeze({
  timeHHMM: '--:--',
  batteryPct: 100,
  profileName: 'Daily',
  hoursLeft: 0,
});

// The complications a face can show, in default order. The editor reorders/selects these; they are
// placed in an equal-width grid row via gridCells, so placement is deterministic and firmware-exact.
export const COMPLICATIONS = Object.freeze(['time', 'battery', 'profile', 'hours']);

export function layoutFace(complications, opts = {}) {
  const { screenW = 480, margin = 16, gap = 8, y = 0, h = 48 } = opts;
  const cells = gridCells(screenW, margin, gap, complications.length);
  return complications.map((id, i) => ({ id, x: cells[i].x, y, w: cells[i].w, h }));
}

// A wire INT decodes to BigInt (see value.js); the firmware's power.hours/battery are int64, so an
// int event arrives here as a BigInt. Accept BigInt or a JS integer, and normalize to a Number for
// the small display fields.
function asInt(data) {
  if (typeof data === 'bigint') return Number(data);
  if (Number.isInteger(data)) return data;
  return null;
}

// Apply one bus event to a face model, returning a new model. Mirrors WatchFace::onEvent: only the
// four bound topics change anything, each type-checked; everything else leaves the model unchanged.
export function applyFaceEvent(model, event) {
  const m = { ...model };
  switch (event.topic) {
    case 'time.tick':
      if (typeof event.data === 'string') m.timeHHMM = event.data;
      break;
    case 'power.profile':
      if (typeof event.data === 'string') m.profileName = event.data;
      break;
    case 'power.hours': {
      const n = asInt(event.data);
      if (n !== null) m.hoursLeft = n;
      break;
    }
    case 'power.battery': {
      const n = asInt(event.data);
      if (n !== null) m.batteryPct = n;
      break;
    }
    default:
      break;
  }
  return m;
}
