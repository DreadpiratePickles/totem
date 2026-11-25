# Open tasks

Updated 2026-11-24. Remove an item when it is done; the session logs keep the history.

## Owner decisions
- Sigmoid ECTemp: implemented on branch `hold/ectemp-sigmoid`, not merged. US 12,426,839 B2 (US Army, active to 2042) claims it. The quadratic model in main has its own Army patent family (US 10,702,165). Get advice before shipping either.
- NVS key scheme for production: flash encryption (current default) or the HMAC eFuse (burns a block, cannot be undone).
- Old stacked PRs #3 to #10 are still open while main has moved on. Close or merge them.
- PR #33 (sensor and clock drivers) conflicts with the device image changes of 2026-11-24.

## Needs hardware
- Nothing in `firmware/device` has run on a chip. It compiles on IDF v6.1.1.
- `esp_fill_random` behind `crypto::IEntropy`, with an entropy source enabled before the radios are up.
- A real motion hub must feed `ArmoryService::onMotion()`, or co-travel never escalates.
- Sealed-log drain to the SD-NAND: the RAM log refuses new records when full (507).
- Field-tune: co-travel distances and times, fall impact 4000 mg, step release 1200 mg, CuSum slack and alarm.

## Known gaps
- `NightlyAggregator` uses sample time / 24 h as the night; there is no sleep detector.
- Remote ID over Wi-Fi NAN action frames is not parsed; `WifiFrame` has no action body.
- `web/codec/pcap.js` does not read pcapng.
- Apple 0x02 "nearby" pairing is inferred from reverse engineering, not Apple's specification.
