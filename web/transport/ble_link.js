// Web Bluetooth transport. Same interface as MockLink (send(command), onEvent(cb)). BROWSER-ONLY
// (navigator.bluetooth), so not imported by the Node tests; the framing/codec it uses is host-tested.
//
// Model: a single GATT service with a write characteristic (commands, length-prefixed) and a notify
// characteristic (events, length-prefixed). The UUIDs are placeholders to be fixed when the watch's
// GATT table lands at hardware bring-up (the firmware NimBLE service is hardware-phase); they live in
// one place here so that is a one-line change.

import { encodeCommand, decodeEvent, frameMessage, FrameReader } from '../codec/frame.js';

// TODO(hardware): replace with the watch's real GATT UUIDs when the NimBLE service is defined.
export const TOTEM_GATT = Object.freeze({
  service: '0000f100-0000-1000-8000-00805f9b34fb',
  commandChar: '0000f101-0000-1000-8000-00805f9b34fb', // write
  eventChar: '0000f102-0000-1000-8000-00805f9b34fb', // notify
});

export class BleLink {
  constructor(uuids = TOTEM_GATT) {
    this._uuids = uuids;
    this._device = null;
    this._commandChar = null;
    this._frames = new FrameReader();
    this._handlers = [];
  }

  // Prompt the user to pick the watch and connect. Must be called from a user gesture.
  async connect() {
    if (!('bluetooth' in navigator)) throw new Error('Web Bluetooth not supported in this browser');
    this._device = await navigator.bluetooth.requestDevice({
      filters: [{ services: [this._uuids.service] }],
    });
    const server = await this._device.gatt.connect();
    const service = await server.getPrimaryService(this._uuids.service);
    this._commandChar = await service.getCharacteristic(this._uuids.commandChar);
    const eventChar = await service.getCharacteristic(this._uuids.eventChar);
    eventChar.addEventListener('characteristicvaluechanged', (e) => this._onChunk(e.target.value));
    await eventChar.startNotifications();
  }

  _onChunk(dataView) {
    const chunk = new Uint8Array(dataView.buffer, dataView.byteOffset, dataView.byteLength);
    let payloads;
    try {
      payloads = this._frames.push(chunk);
    } catch {
      // Length prefix beyond the frame cap => desynced stream; drop the link rather than throw out
      // of the notification handler.
      this.disconnect();
      return;
    }
    for (const payload of payloads) {
      let event;
      try {
        event = decodeEvent(payload);
      } catch {
        continue;
      }
      for (const h of this._handlers) h(event);
    }
  }

  async send(command) {
    if (!this._commandChar) throw new Error('not connected');
    await this._commandChar.writeValueWithResponse(frameMessage(encodeCommand(command)));
    return true;
  }

  onEvent(cb) {
    this._handlers.push(cb);
  }

  disconnect() {
    try { this._device?.gatt?.disconnect(); } catch { /* ignore */ }
    this._device = this._commandChar = null;
  }
}
