# TOTEM Web Companion

Browser companion for the TOTEM watch — see `docs/firmware-web-companion-spec.md` for the full design.
Built in phases as stacked PRs; this is **R8a — the codec core**.

## What's here (R8a)

Pure, host-tested byte-format codecs, with **no DOM and no Web APIs**, so every format rule is testable
under Node and reused unchanged in the browser UI later:

- `codec/sealed_log.js` — parse the firmware's signed sealed-log export (`TSL1`), verify the device
  **Ed25519** signature and the **BLAKE2b** hash chain, and decrypt each record with the owner's
  **X25519** secret key via **XChaCha20-Poly1305**. The owner key never touches the watch.
- `codec/pcap.js` — parse/validate a classic libpcap capture (both linktypes the firmware emits).
- `codec/hex.js` — byte helpers.

Crypto is **libsodium-wrappers** (exact-pinned), which runs identically in Node and the browser.

## Parity is pinned to the firmware, mechanically

The tests do not check the codec against itself — they check it against **golden vectors emitted by the
firmware's own encoders**. `firmware/tools/export_web_fixtures.cpp` (CMake target `export_web_fixtures`)
writes `fixtures/` straight from `SealedLog`/`PcapWriter`/`RealSealer`. If a firmware format changes,
regenerate and the companion tests that read the fixtures break — so parity can't silently drift.

The headline test (`test/sealed_log.test.js`) decrypts a Monocypher-sealed blob with libsodium and
asserts the known plaintexts, proving X25519 + BLAKE2b + XChaCha20-Poly1305 + Ed25519 are byte-compatible
across the two crypto stacks.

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

## Coming in later phases

- **R8b** — watch-face editor + settings over a mock transport (`face_config.js` layout parity).
- **R8c** — Web Serial / Web Bluetooth transport + the Ferrum bus `value`/`frame` codec (designed
  together with the firmware's transport serialization, which does not exist yet).
- **R8d** — firmware flashing (esptool-js).
