// Firmware flasher over Web Serial using esptool-js. BROWSER-ONLY: it imports esptool-js and uses
// navigator.serial, so the Node tests never load it. The host-testable half — validating WHERE each
// image is written and the progress math — lives in ../codec/flash_manifest.js and is covered there.
//
// Hardware-phase note: the esptool-js writeFlash option shape is per esptool-js 0.7.x; it needs a
// real ESP32-S3 on the dock to exercise end to end (like the BLE GATT UUIDs, it is a thin shell over
// tested logic, validated at hardware bring-up).

import { ESPLoader, Transport } from 'esptool-js';

import { validateFlashPlan, makeFlashProgress } from '../codec/flash_manifest.js';

// esptool-js wants each image's bytes as a latin1 "binary string".
function toBinaryString(u8) {
  let s = '';
  for (const b of u8) s += String.fromCharCode(b);
  return s;
}

export class Flasher {
  constructor() {
    this._port = null;
    this._transport = null;
    this._loader = null;
  }

  // Prompt for the dock's serial port, connect, and detect the chip. Must be called from a user
  // gesture. Returns the detected chip name.
  async connect({ baudRate = 921600 } = {}) {
    if (!('serial' in navigator)) throw new Error('Web Serial not supported in this browser');
    this._port = await navigator.serial.requestPort();
    this._transport = new Transport(this._port, true);
    this._loader = new ESPLoader({ transport: this._transport, baudrate: baudRate, romBaudrate: 115200 });
    await this._loader.main();
    return (this._loader.chip && this._loader.chip.CHIP_NAME) || 'unknown';
  }

  // images: [{ name, offset, data: Uint8Array }]. Validates the layout FIRST (throws on overlap /
  // misalignment / overflow before any write), then flashes, reporting 0..100 via onProgress.
  async flash(images, onProgress) {
    if (!this._loader) throw new Error('not connected');
    const plan = validateFlashPlan(images.map(({ name, offset, data }) => ({ name, offset, size: data.length })));
    const progress = makeFlashProgress(plan);
    const fileArray = images.map(({ offset, data }) => ({ data: toBinaryString(data), address: offset }));
    await this._loader.writeFlash({
      fileArray,
      flashSize: 'keep',
      eraseAll: false,
      compress: true,
      reportProgress: (fileIndex, written) => {
        progress.update(images[fileIndex].name, written);
        if (onProgress) onProgress(progress.percent(), images[fileIndex].name);
      },
    });
    return progress.percent();
  }

  async disconnect() {
    try {
      await this._transport?.disconnect();
    } catch {
      /* ignore */
    }
    this._port = this._transport = this._loader = null;
  }
}
