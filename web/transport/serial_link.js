// Web Serial transport. Same interface as MockLink (send(command), onEvent(cb)) so everything built
// against the mock works unchanged. BROWSER-ONLY: it uses navigator.serial, so it is not imported by
// the Node tests. All the framing/codec it relies on is host-tested in frame.js/value.js; this file
// is the thin I/O shell around them.
//
// Wire: each message is length-prefixed (frameMessage); outbound = encoded Command, inbound frames =
// encoded Event. The watch dock presents a USB CDC serial port.

import { encodeCommand, decodeEvent, frameMessage, FrameReader } from '../codec/frame.js';

export class SerialLink {
  constructor() {
    this._port = null;
    this._writer = null;
    this._reader = null;
    this._frames = new FrameReader();
    this._handlers = [];
    this._reading = false;
  }

  // Prompt the user to pick the watch's serial port and open it. Must be called from a user gesture.
  async connect({ baudRate = 115200 } = {}) {
    if (!('serial' in navigator)) throw new Error('Web Serial not supported in this browser');
    this._port = await navigator.serial.requestPort();
    await this._port.open({ baudRate });
    this._writer = this._port.writable.getWriter();
    this._readLoop(); // fire and forget
  }

  async _readLoop() {
    this._reading = true;
    this._reader = this._port.readable.getReader();
    try {
      while (this._reading) {
        const { value, done } = await this._reader.read();
        if (done) break;
        if (!value) continue;
        let payloads;
        try {
          payloads = this._frames.push(value);
        } catch {
          // A length prefix beyond the frame cap means the stream is desynced; drop the link
          // cleanly rather than letting the error escape as an unhandled rejection.
          break;
        }
        for (const payload of payloads) {
          let event;
          try {
            event = decodeEvent(payload);
          } catch {
            continue; // drop a single malformed frame, keep the link
          }
          for (const h of this._handlers) h(event);
        }
      }
    } finally {
      try { this._reader.releaseLock(); } catch { /* already released */ }
    }
  }

  async send(command) {
    if (!this._writer) throw new Error('not connected');
    await this._writer.write(frameMessage(encodeCommand(command)));
    return true;
  }

  onEvent(cb) {
    this._handlers.push(cb);
  }

  async disconnect() {
    this._reading = false;
    try { await this._reader?.cancel(); } catch { /* ignore */ }
    try { this._writer?.releaseLock(); } catch { /* ignore */ }
    try { await this._port?.close(); } catch { /* ignore */ }
    this._port = this._writer = this._reader = null;
  }
}
