# TOTEM Web Companion — design spec (R8)

**Status:** design, 2026-11-05. The last original feature. Owner-confirmed in scope.

## 1. What it is

A single-page browser app that pairs with a TOTEM watch over **Web Serial** (USB dock) or **Web
Bluetooth** (GATT) and speaks the watch's existing **Ferrum bus** protocol. No server, no build step
required to run (static files); it is the off-watch surface for the things a keyboardless, screenless
watch is awkward at:

1. **Settings** — read/write watch config (face selection, armory toggles, wellness thresholds,
   mesh identity display) via bus commands/events.
2. **Watch-face editor** — edit the face-config model, preview it in the browser using the same
   layout math the firmware uses, and push it to the watch.
3. **Sealed-log decrypt & verify** — the owner pulls the signed sealed-log blob off the watch and
   decrypts/verifies it *in the browser with their own key*; the watch never holds the private key.
4. **PCAP download** — pull the Armory capture buffer and save a `.pcap` the user opens in Wireshark.
5. **Firmware flashing** — flash a build over Web Serial (esptool-js).

## 2. Hard constraints (what makes this gradeable)

- **Protocol parity with the firmware is the spec.** Every byte format the companion reads or writes
  is defined by firmware source, not reinvented here. The authorities are:
  - Sealed log: `firmware/core/security/sealed_log.cpp` (`exportSignedBlob`) and
    `firmware/core/security/real_sealer.{hpp,cpp}`. Export = `"TSL1"` ‖ `u32 count` ‖ for each record
    `{u32 len, blob[len]}` ‖ `chainHead[32]` ‖ `Ed25519 sig[64]` over everything before the sig.
    Each record `blob` = `ephPub[32] ‖ nonce[24] ‖ mac[16] ‖ ciphertext[N]`, opened with
    `shared = X25519(ownerSk, ephPub)` then XChaCha20-Poly1305. BLAKE2b for the chain step.
  - PCAP: the `armory.pcap.export` (Tier-3) → `capture.exported` event carries
    `{linktype, bytes, pcap}` (`firmware/core/services/capture_service.cpp`); the blob is classic
    libpcap (`firmware/core/capture/pcap_writer.*`), linktype **127** (radiotap) or **256**
    (BLE LL PHDR, now `AA‖PDU‖CRC` per R5). The companion just saves it — but a parse check
    (magic `0xA1B2C3D4`, record walk) guards against a truncated pull.
  - Bus frames: `ferrum::Command {topic, args, tier}` and `ferrum::Event {topic, data}` where
    `ferrum::Value` is null/bool/int/bytes/string/map (`firmware/core/bus/value.*`).
- **Crypto must match Monocypher.** Use `libsodium-wrappers` (X25519, XChaCha20-Poly1305, Ed25519,
  BLAKE2b) — the same primitives `core/crypto/primitives.*` wraps. Decrypt/verify is validated
  against **golden vectors the firmware emits** (see §5), not against the companion's own output.
- **Tier-3 actions need the watch's confirmation.** `armory.pcap.export` and the sealed-log export
  are Tier-3: the companion sends the request, and the *watch* gates it behind the crown-hold latch
  (`SecurityService` / `ConfirmTicket`). The companion shows "confirm on watch", never bypasses it.
- **The private key never leaves the user.** Sealed-log decrypt happens in the browser from a key the
  user supplies (file or passphrase-derived); the companion holds it only in memory for the session.

## 3. Architecture

Three layers, mirroring the firmware's own split so the testable logic has no I/O in it:

- **`codec/` (pure, host-tested, no DOM, no Web APIs):** `value.js` (Ferrum Value encode/decode),
  `frame.js` (Command/Event framing over a byte stream), `sealed_log.js` (parse + decrypt + verify
  signature + verify hash chain), `pcap.js` (validate/parse), `face_config.js` (the face model +
  the layout math ported from `core/ui/layout.*`). **This is where the tests live.**
- **`transport/` (thin, mockable):** `ISerialLink` / `IBleLink` with one implementation each over Web
  Serial / Web Bluetooth, plus a `MockLink` that replays firmware-emitted fixtures for tests and for
  running the whole UI with no watch attached.
- **`ui/` (DOM):** the five panels above, each a small module that calls `codec` + a `transport`.

**Stack:** vanilla ES modules, no framework. Dependencies pinned, exact versions: `libsodium-wrappers`
(crypto) and `esptool-js` (flashing) only. Tests run under **`node:test`** (no browser needed) against
the `codec/` layer and the `MockLink`. Lives in a new top-level `web/` directory, kept out of the
firmware CMake build.

## 4. Testability — host-first, like the firmware

Everything that can be wrong in a format is in `codec/` and runs under Node:
- `sealed_log.js`: decrypts a firmware-emitted golden blob to known plaintext; rejects a tampered
  ciphertext (MAC fail), a broken hash chain, and a bad Ed25519 signature.
- `pcap.js`: accepts a firmware-emitted golden pcap (both linktypes); rejects truncated/!magic.
- `value.js` / `frame.js`: round-trip every Value kind; reject malformed frames without throwing.
- `face_config.js`: the ported layout math matches firmware golden coordinates.
Transport and UI are exercised against `MockLink` fixtures; real Web Serial/BLE connection is the
only hardware-phase piece and is a thin adapter behind the tested interface.

## 5. Golden-vector bridge (firmware → companion)

To keep parity honest, add a tiny firmware test-only exporter that writes the canonical fixtures the
companion tests consume: a sealed-log blob for a known owner keypair + plaintext, a pcap for a known
frame set, and a few Value/Command encodings. Checked into `web/fixtures/` with the keypair/plaintext
documented. If the firmware format changes, its own test regenerates the fixture and the companion
test breaks — the parity check is mechanical, not manual.

## 6. Build order (phased; each phase is a stacked PR of its own)

1. **R8a — codec core:** `value.js`, `frame.js`, `pcap.js`, `sealed_log.js` + Node tests + the
   firmware golden-vector exporter. No UI. (The highest-value, fully host-testable slice.)
2. **R8b — face editor + settings** over `MockLink`, with `face_config.js` layout parity.
3. **R8c — transport adapters** (Web Serial, then Web Bluetooth) + the live panels.
4. **R8d — flashing** (esptool-js) and packaging.

## 7. Out of scope / deferred

- Real over-the-air BLE connection testing needs the watch (hardware phase); the protocol logic is
  host-tested without it.
- No account, no cloud, no telemetry — consistent with the off-grid posture.
- Neuromotor/EMG UI is v2 (deferred with the rest of EMG).
