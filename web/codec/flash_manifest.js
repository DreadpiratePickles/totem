// Firmware flash-plan validation and progress — the host-testable half of R8d. The actual flashing
// (esptool-js over Web Serial) is browser-only in ../transport/flasher.js; everything that can be
// wrong about *where* images get written is validated here, under Node, before a byte touches flash.

export const FLASH_SIZE = 16 * 1024 * 1024; // ESP32-S3R8: 16 MB
export const SECTOR = 0x1000; // 4 KiB flash erase sector — write offsets must be sector-aligned

export class ManifestError extends Error {}

// entries: [{ name?, offset, size }]. Validates integer/sector-aligned offsets, positive sizes,
// each region within flashSize, and NO two regions overlapping. Returns the entries sorted by
// offset (names defaulted). Throws ManifestError on any violation — a bad plan must never reach the
// device, where a wrong offset could overwrite the bootloader or run off the end of flash.
export function validateFlashPlan(entries, flashSize = FLASH_SIZE) {
  if (!Array.isArray(entries) || entries.length === 0) throw new ManifestError('empty flash plan');
  const norm = entries.map((e, i) => {
    const name = String(e && e.name != null ? e.name : `region${i}`);
    const { offset, size } = e || {};
    if (!Number.isInteger(offset) || offset < 0) throw new ManifestError(`${name}: offset must be a non-negative integer`);
    if (!Number.isInteger(size) || size <= 0) throw new ManifestError(`${name}: size must be a positive integer`);
    if (offset % SECTOR !== 0) throw new ManifestError(`${name}: offset 0x${offset.toString(16)} is not ${SECTOR}-byte aligned`);
    if (offset + size > flashSize) throw new ManifestError(`${name}: region [0x${offset.toString(16)}, +${size}) exceeds flash size ${flashSize}`);
    return { name, offset, size };
  });
  const sorted = [...norm].sort((a, b) => a.offset - b.offset);
  for (let i = 1; i < sorted.length; i++) {
    const prev = sorted[i - 1];
    if (sorted[i].offset < prev.offset + prev.size) {
      throw new ManifestError(`regions overlap: ${prev.name} [+${prev.size}@0x${prev.offset.toString(16)}] and ${sorted[i].name} @0x${sorted[i].offset.toString(16)}`);
    }
  }
  return sorted;
}

// A pure progress tracker the browser flasher feeds per-region byte counts into. Host-testable so the
// UI's progress bar math is covered without a device.
export function makeFlashProgress(plan) {
  const sizes = new Map(plan.map((e) => [e.name, e.size]));
  const written = new Map(plan.map((e) => [e.name, 0]));
  const total = plan.reduce((s, e) => s + e.size, 0);
  return {
    update(name, bytes) {
      if (!sizes.has(name)) throw new ManifestError(`progress for unknown region ${name}`);
      const clamped = Math.max(0, Math.min(bytes, sizes.get(name)));
      written.set(name, clamped);
    },
    percent() {
      if (total === 0) return 100;
      let done = 0;
      for (const v of written.values()) done += v;
      return Math.floor((done / total) * 100);
    },
    done() {
      return this.percent() >= 100;
    },
  };
}
