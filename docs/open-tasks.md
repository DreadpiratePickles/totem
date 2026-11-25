# Open tasks

Updated 2026-11-25. Remove an item when it is done; the session logs keep the history.

## Next: host-testable known gaps
PR #35 (mesh availability) merged on 2026-11-25. One branch per item from "Known gaps".

## Owner decisions
- Sigmoid ECTemp: implemented on branch `hold/ectemp-sigmoid`, not merged. US 12,426,839 B2 (US Army, active to 2042) claims it. The quadratic model in main has its own Army patent family (US 10,702,165). Get advice before shipping either.
- NVS key scheme for production: flash encryption (current default) or the HMAC eFuse (burns a block, cannot be undone).
- Old stacked PRs #3 to #10 are still open while main has moved on. Close or merge them.
- Paired-companion policy: External T1 callers may read `wellness.snapshot` and control armory and capture (pinned by tests, used by the companion). Nothing connects External yet. Decide authentication before an ingress exists.
- An unenrolled watch unlocks on wrist presence (setup posture). Decide whether a release image must enrol first.
- PR #33 (sensor and clock drivers) conflicts with the device image changes of 2026-11-24.

## Needs hardware
- Board layout: not fab-ready (`hardware/LAYOUT_HANDOFF.md`: 1108 DRC errors, 340 unconnected, stand-in antenna and NFC footprints). Owner's, in KiCad.
- Nothing in `firmware/device` has run on a chip. It compiles on IDF v6.1.1.
- `esp_fill_random` behind `crypto::IEntropy`, with an entropy source enabled before the radios are up.
- A real motion hub must feed `ArmoryService::onMotion()`, or co-travel never escalates.
- Sealed-log drain to the SD-NAND: the RAM log refuses new records when full (507).
- Field-tune: co-travel distances and times, fall impact 4000 mg, step release 1200 mg, CuSum slack and alarm.

## Known gaps
- The live illness state absorbs an illness within seconds (per-tick EWMA) and reads Normal for most of an ill night. `nightlyTrend()` is the reliable signal; no event exposes it yet. A fix needs a sleep detector.
- A lone knock above 4 g followed by 5 s of stillness still confirms a fall. `kSettleMs` is capped at 500 by a pinned cancel test.
- `NightlyAggregator` checks samples per night, not per channel.
- Eight or more consecutive bad timestamps that agree are believed, and can close a night early.
- The re-auth credential is RAM-only: after a power cycle the watch is unenrolled, so presence unlocks it and anyone can enrol. Needs encrypted NVS on the device.
- A `seal_log` with the hybrid profile needs about 19 to 20 KB of stack (summed from -fstack-usage); size that task accordingly.
- On an unenrolled watch each wrist bounce starts a new hybrid log segment (1130 bytes).
- Mesh availability under replay is bounded, not absent (spec section 4): with about 71 recordings on a full SF7 channel a connection took 19 s median, 183 s worst, and one replayed Hello a second over many contacts makes texts fail. A text ends as Failed after 20 s and must be resent.
- A link-key holder can still use up the message ids of a peer that is not bound (F3 for unbound peers): its text is acked and not shown. Tap to fix.
- Whoever is tapped first keeps a 48-bit id: a colliding card tapped later is refused, and `IContactStore` has no removal.
- `IContactStore::bind` is not capped at 256. Past 256 bound contacts forged frames drain the shared derivation budget and can block a contact that is not cached; the pair table can reach 368 KB, and `MeshService::tick` hashes every key.
- A bound contact that keeps re-handshaking keeps one message to itself pending for ever. `flush_` also reports success when it transmitted nothing.
- `MeshService::tick(now)` and the board clock must be one time base, or sessions expire early.
- The device image compiles none of `core/mesh` or `core/crypto`: neither has been built with the Xtensa toolchain.
- MeshCore's `MAX_PACKET_PAYLOAD` is 184: a version 3 frame leaves 126 bytes of text. Its adapter must lower `kMaxBody` or fragment.
- A bound contact is only spoken to over version 3, so both people must tap before messages flow.
- Any link-key holder can fill the 256-message log with version 2 texts and push stored messages out of it.
- Version 2 frames from unbound peers carry no freshness, so a recording replays after a reboot.
- `@noble/post-quantum` 0.7.1 (companion only) has no independent audit; it passes the draft-11 vectors.
- ML-KEM and Noise cost on the ESP32-S3 (time, stack) is unmeasured.
- Co-travel holds 512 addresses; a larger local flood between two sightings still hides a tag.
- Two capture buffers of 2 MiB plus an export copy do not all fit comfortably in 8 MB PSRAM; stream the export at bring-up.
- The signed log export has no boot or session id, so a 0-record export is identical after every reboot.
- `NightlyAggregator` uses sample time / 24 h as the night; there is no sleep detector.
- Remote ID over Wi-Fi NAN action frames is not parsed; `WifiFrame` has no action body.
- `web/codec/pcap.js` does not read pcapng.
- Apple 0x02 "nearby" pairing is inferred from reverse engineering, not Apple's specification.
