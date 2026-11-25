# TOTEM Web Companion

Browser companion for the TOTEM watch — see `docs/firmware-web-companion-spec.md` for the full design.
Built in phases as stacked PRs; **R8a (codec core)** and **R8b (face/settings)** have landed.

## What's here

Pure, host-tested logic, with **no DOM and no Web APIs**, so every rule is testable under Node and
reused unchanged in the browser UI later:

**R8a — byte-format codecs**
- `codec/sealed_log.js` — parse the firmware's signed sealed-log export (`TSL1`), verify the device
  **Ed25519** signature and the **BLAKE2b** hash chain, and decrypt each record with the owner's
  secret key via **XChaCha20-Poly1305**. The owner key never touches the watch. Two profiles: X25519
  (`0x01`, pass the secret as a `Uint8Array`) and hybrid X-Wing (`0x02`, pass `{ xwingSeed }`). The key
  you pass decides the profile; records of any other profile are refused.
- `codec/pcap.js` — parse/validate a classic libpcap capture (both linktypes the firmware emits).
- `codec/hex.js` — byte helpers.

Crypto is **libsodium-wrappers** plus **@noble/post-quantum** for X-Wing (both exact-pinned), which run
identically in Node and the browser. @noble/post-quantum is self-audited only (0.6.1, April 2026); no
independent audit has been published. Its X-Wing is checked against the draft's own vectors in
`test/sealed_log_hybrid.test.js`.

**R8b — face layout + settings**
- `codec/face_config.js` — `gridCells` / `barFillPx` ported byte-for-byte from `core/ui/layout.cpp`
  (pinned by `fixtures/layout.json`), the face presentation model, `layoutFace` placement, and
  `applyFaceEvent` (the WatchFace bus binding).
- `codec/settings.js` — builders + validation for the config-bearing bus commands, with bounds that
  mirror the firmware decoders (submode 0..6, band Ble/Wifi24, channel u16).
- `transport/mock_link.js` — a no-I/O transport stand-in (records commands, replays events) with the
  same shape the real Web Serial / Web Bluetooth links will have in R8c.

## Parity is pinned to the firmware, mechanically

The tests do not check the codec against itself — they check it against **golden vectors emitted by the
firmware's own encoders**. `firmware/tools/export_web_fixtures.cpp` (CMake target `export_web_fixtures`)
writes `fixtures/` straight from `SealedLog`/`PcapWriter`/`RealSealer`. If a firmware format changes,
regenerate and the companion tests that read the fixtures break — so parity can't silently drift.

The headline test (`test/sealed_log.test.js`) decrypts a Monocypher-sealed blob with libsodium and
asserts the known plaintexts, proving X25519 + BLAKE2b + XChaCha20-Poly1305 + Ed25519 are byte-compatible
across the two crypto stacks. `test/sealed_log_hybrid.test.js` does the same for the hybrid profile:
sealed by mlkem-native + Monocypher, opened by noble + libsodium.

## Run

```bash
cd web
npm install
npm test
```

## Regenerate fixtures (only when a firmware format changes)

```bash
cd firmware
cmake -S . -B build -DTOTEM_TESTS=ON
cmake --build build --target export_web_fixtures
./build/export_web_fixtures ../web/fixtures
```

**R8c — bus wire codec + transport**
- `codec/value.js` — `ferrum::Value` codec, byte-compatible with the new `firmware/core/bus/wire_codec.cpp`
  (int64 ↔ BigInt, double ↔ number, bytes ↔ Uint8Array, map keys sorted by UTF-8 bytes). Pinned by
  `fixtures/bus.json`.
- `codec/frame.js` — `Command`/`Event` codec + length-prefixed stream framing (`FrameReader`).
- `transport/serial_link.js`, `transport/ble_link.js` — Web Serial / Web Bluetooth links with the same
  `send`/`onEvent` interface as `MockLink` (browser-only; all framing/codec they use is host-tested).

**R8d — firmware flashing**
- `codec/flash_manifest.js` — host-tested flash-plan validation (sector-aligned offsets, within the
  16 MB flash, no overlapping regions) and the progress-tracker math. A bad layout is rejected before
  a byte reaches the device.
- `transport/flasher.js` — Web Serial flasher over **esptool-js** (exact-pinned); browser-only thin
  shell that validates the layout via `flash_manifest.js`, then writes. Hardware-phase to exercise
  end to end.

**The companion is feature-complete** for the simulator milestone: sealed-log decrypt, pcap, face
layout, settings, the bus wire codec + Serial/BLE transports, and flashing. Real device I/O (Serial/
BLE connect, flashing a live chip) is the only hardware-phase piece; all byte-format and validation
logic is host-tested.
