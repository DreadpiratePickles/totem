// A transport stand-in for host tests and for running the UI with no watch attached. It has the
// same shape a real Web Serial / Web Bluetooth link will expose in R8c -- send(command) and
// onEvent(cb) -- but records commands and replays events as plain JS objects, with no byte
// serialization and no I/O. R8c adds the real links behind this same interface.

export class MockLink {
  constructor() {
    this.sent = [];
    this._handlers = [];
  }

  // Send a { topic, args } command; records it and reports accepted. Returns true like a real link.
  send(command) {
    if (!command || typeof command.topic !== 'string') throw new Error('command needs a topic');
    this.sent.push(command);
    return true;
  }

  // Subscribe to events delivered from the (mock) watch.
  onEvent(cb) {
    this._handlers.push(cb);
  }

  // Test/driver helper: deliver an { topic, data } event as if the watch emitted it.
  deliver(event) {
    for (const h of this._handlers) h(event);
  }

  // Convenience for assertions.
  lastSent() {
    return this.sent[this.sent.length - 1];
  }
}
