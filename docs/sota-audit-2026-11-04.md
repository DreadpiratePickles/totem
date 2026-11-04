# TOTEM — State-of-the-Art Audit (2026-11-04)

> Five parallel research agents read the real implementation for each domain and benchmarked it
> against 2026 bleeding-edge standards. This document is the synthesis: cross-cutting themes, the
> per-domain findings, what is already current, and a prioritized remediation roadmap. Findings
> flagged by the agents as `[unverified]` need a primary-source check before they go into code or a
> battery budget. The authoritative state remains the repo + the open PRs; this is a point-in-time
> map of the gap to SOTA.

---

## 0. The three cross-cutting themes

1. **Two latent correctness bugs are hidden behind sim-fed tests.** Both the wellness HRV path and
   the Armory drone parser are *wrong against real-world data* but pass their suites because the
   simulator feeds them the same (wrong) layout they decode. These are the top priority — they are
   defects, not just "not cutting edge."
   - `vitals_window.cpp` — `rmssd()` takes successive RR differences with no timestamp-gap check, so
     one missed/extra beat corrupts the whole 5-minute HRV value.
   - `odid.cpp` — the OpenDroneID field offsets and the carrier (manufacturer-data vs the correct
     Service-Data AD) are wrong; real drone Remote ID parses as garbage.

2. **Every seam is narrower than both the hardware and the algorithms want.** The single highest-
   leverage structural change across four of five domains is *widening the seams*:
   - `ISensorSource` exposes flat scalar `int32` channels → no PPG waveform/quality, no 3-axis IMU,
     no heat flux, no EDA. The Rev B PCB (`docs/pcb-design-spec-revB.md`) already carries an AFE4500,
     EDA electrodes, dual TMP117, a gSKIN heat-flux sensor, and a **BHI260AP smart sensor hub** — the
     firmware seam can't see any of it.
   - `BleAdv`/`IScanSource` has no address-type, no service-data AD, no PHY/channel → can't do
     randomized-MAC fingerprinting, correct ODID, or tracker detection.
   - `IMeshStack` is opaque-bytes-to-a-6-byte-peer → can't carry Meshtastic's NodeNum/channel/port/
     hop metadata or delivery events.
   - The HAL (`hal.hpp`) has only clock/display/touch/crown/haptics → **no seams exist yet** for IMU/
     sensor-hub, PPG, temperature, ALS, GNSS, radio PHY, NFC, or power.
   - The recommended shape is **event/FIFO-driven seams** (esp. an `IMotionHub` for the BHI260AP) so
     the sensor hub does gait/step/fall classification and the ESP32 sleeps.

3. **A locked architecture decision is now reversed, and the docs already contradict each other.**
   The Meshtastic requirement conflicts with `docs/firmware-os-architecture-spec.md`, which explicitly
   chose MeshCore and avoided Meshtastic over its GPL-3 licence; `README.md` meanwhile already says
   "Meshtastic". This needs an **ADR** (licence + trademark + radio-sharing), not just an adapter —
   it's the single biggest remediation, and it has a legal dimension (see §4).

---

## 1. Wellness / biosignals

**Already SOTA (keep):** RMSSD as the primary HRV metric (matches Whoop/Oura/Garmin/Fitbit); ECTemp
as the HR-only core-temp approach (still the most-validated; ML/hybrid variants show no durable
cross-dataset gain); feeding it 1-minute mean HR; Moran PSI with the 0–10 clamp; the non-medical
framing; the injected-clock time-keyed window design; baseline-relative multi-signal fusion for
illness (HR↑, HRV↓, temp↑, resp↑).

**Gaps (ranked):**
- **[Bug] RMSSD gap** — `rmssd()` has no timestamp-gap check; skip a successive difference when
  `t[i]−t[i−1] > ~1.5× local RR`. ~5-line fix. Then add Lipponen-Tarvainen (2019) ectopic/missed-beat
  correction and RR plausibility bounds (300–2000 ms), and report valid-beat % with every HRV value.
- **[High] No motion/quality gating on HRV** — wrist HRV is only trustworthy at rest/asleep. Needs a
  per-sample quality/perfusion channel (seam) and a return-nullopt-below-threshold rule.
- **[High] Baseline is tick-based, not time-based** — α=0.05 *per service tick* means warm-up can
  finish in minutes and the time constant tracks service cadence. Move to one nightly value per
  channel (nocturnal ln(RMSSD), lowest sustained HR, nocturnal skin-temp median), 7-day rolling + 30–
  60-day baseline with per-channel SD, α per-day, and **freeze updates while illness ≥ Watch**.
- **[High] ECTemp has a 2025 successor** — Buller/Looney's **sigmoid** (generalized-logistic)
  observation model (US patent 12,426,839 B2, granted 2025-09-30; equations in Buller 2020,
  doi:10.1088/1361-6579/ab934b) replaces the 2013 quadratic; fits low/high CT better. Pull the exact
  constants from Buller 2020 (not the garbled patent text). Regardless, re-init to **CT0=37.0,
  v0=0.02** (2022 elite-athlete validation, de Korte et al.) instead of 37.1/0. Document the high-CT
  sensitivity limit (~48% above 39.0 °C) in UI text.
- **[High] Illness/readiness use fixed absolute thresholds** (+5 bpm, −20% RMSSD…) instead of the
  wearer's own SD. Move to per-channel z-scores + multi-night persistence (CuSum/EWMA control chart,
  ≥2 nights × ≥2 channels for Watch, hysteresis). Readiness → ln(RMSSD)/z-score units, not raw gains.
  (Mishra 2020 Nat Biomed Eng; Oura Symptom Radar needs ≥7 nights/14.)
- **[High] Fall detection latches on dip→spike with no confirmation** — a hand slap can trigger. Needs
  post-impact inactivity + orientation check + gyro (the BHI260AP has it), drop the free-fall-first
  requirement, and a staged threshold-pretrigger → small 1D-CNN (<50 KB int8, ~100 ms on S3) → haptic
  cancel prompt. Train on KFall/SisFall; no clinical claims.
- **[Med] Step counting** — single fixed 1500 mg crossing is the weakest method; move to a frequency-
  domain cadence estimate gated by a locomotion classifier.
- **[Med] Respiration/SpO2** — scalar channels hide method/confidence; estimate respiration from PPG
  baseline-wander + RSA fusion, nocturnal only; keep SpO2 a night-dip trend with no absolute claims
  (wrist reflectance SpO2 RMSE ~3.2%, skin-tone concerns).

**New sensor inputs needed (seam):** 3-axis accel @100 Hz ±16 g, gyro, barometer, PPG quality/
perfusion, raw red/IR ratio, 2nd skin-temp, heat flux, EDA. Rev B already has most; barometer is the
main addition.

---

## 2. Armory RF detection + Capture (PCAP)

**Already SOTA (keep):** passive-only seam (no TX method anywhere); correct linktypes (127 radiotap /
256 BLE-LL-PHDR) + channel map (37→0, 38→12, 39→39) + ref AA 0x8E89BED6; byte-exact classic pcap;
valid radiotap base structure/alignment; shared `match_fields` single-source design; the ODID
header-nibble convention and bounds-safe parsing style; honest "2.4 GHz-only, no connected-mode
sniffing" spec.

**Gaps (ranked):**
- **[Bug] ODID field offsets are wrong** — we read Basic-ID serial from byte 1 (should be UAS-ID
  bytes 2–21) and lat/lon from bytes 1–8 (should be lat 5–8, lon 9–12, int32 ×1e-7). Real drone
  traffic → garbage.
- **[Bug] ODID carrier is wrong** — BLE Remote ID is a **Service-Data AD** (type 0x16, UUID 0xFFFA,
  app code 0x0D), not manufacturer-data (0xFF); `BleAdv` has no service-data field. Message Pack
  (type 0xF) and the Wi-Fi NAN Action-frame carrier are unhandled; legacy BLE is one message/advert so
  a per-transmitter accumulator keyed on UAS-ID is required. Missing message types: Auth(2), Self-ID(3),
  System(4), Operator-ID(5), Pack(0xF). (opendroneid-core-c is the reference.)
- **[High] FlockWatch can't detect real Flock hardware** — the trigger `"deflock"` is a sim
  placeholder and the Flock DB entry has no OUI (dead path). Community detectors (FlipDeFlock,
  flock-you-esp32) use a tiered OUI list + factory-default MACs + SSID patterns + empty-SSID probe +
  BLE company 0x09C8 + Raven UUIDs, with a Possible/Likely confidence tier. We have no confidence
  model. (Verify each value against deflock.me datasets before shipping.)
- **[High] No unwanted-tracker class** — `Category::Tracker` is declared but empty. Add a
  **TrackerWatch** submode: DULT `0xFCB2` (near-owner bit), Google FMDN `0xFEAA` (frame 0x40/0x41),
  Apple Find My (company 0x004C type 0x12), Tile/Samsung/Chipolo. Critically needs **longitudinal
  state** — a separated tracker holds one address for 24 h — so the 5-min addr-keyed TTL table can't
  express the signal; add first-seen/duration/max-address-lifetime + co-presence with own IMU motion.
- **[High] OUI matching applied blindly in the randomized-MAC era** — we don't capture BLE address
  type, so we can't tell public from random; "Flock Camera net." Wi-Fi units use locally-administered
  MACs. Store `addrType`, apply OUI only to public/globally-administered addresses, and add an AD-
  structure fingerprint (ordered AD types/lengths, flags, TX power, appearance, company id, service-
  data UUIDs, Apple Continuity sub-types, Fast Pair 0xFE2C) for random addresses.
- **[Med] No Wi-Fi probe-request fingerprinting** — capture IE tag-ID list/order, HT/ext-cap bytes,
  vendor-IE OUIs, rates, sequence number, burst timing; hash to a compact feature id (Baccichet-style).
- **[Med] BLE pcap framer likely produces malformed Wireshark packets** — linktype 256 is the LL
  packet (4-byte AA, PDU, 3-byte CRC); we prepend the PHDR with no AA/CRC and flags=0. Either
  synthesize AA+CRC with *truthful* flags, or switch to linktype 201 (HCI H4 with PHDR) which matches
  what the ESP32 controller actually delivers. Unit-test that tshark dissects it.
- **[Med] Radiotap too thin / Wi-Fi timestamps not wall-clock** — set channel flags (2 GHz + CCK/
  OFDM), add TSFT/rate/MCS/noise, reason about the FCS flag, and add an RTC-epoch offset (files
  currently date to 1970).
- **[Med] pcapng not offered** — classic pcap stays the compatible default; offer pcapng for multi-
  interface (127+256/201) + per-packet `opt_comment` carrying the matched vendor/detection label.
- **[Med] BLE 5 extended advertising / Coded PHY not modelled** — ODID long-range uses ext-adv on
  Coded PHY; `BleAdv` stores no PHY and `IScanSource` has no PHY selection.

**Hardware honesty:** one shared 2.4 GHz radio (time-slicing is correct); Wi-Fi is 2.4 GHz legacy
only (6E/7 invisible — correctly out of scope); the BLE controller gives HCI advertising reports
(address type, event type, RSSI, AD bytes), not raw LL packets with AA/CRC/channel — which is exactly
why linktype 201 is the honest capture choice.

---

## 3. Mesh / LoRa / GNSS

**Already SOTA (keep):** the `IMeshStack` seam *idea* (needs typing, not replacing); simulator-first
determinism; the `MeshService` bus contract + Ferrum tier rule (frames never reach T2+ handlers);
`IContactStore`/`IConversationStore` boundaries + strict never-throw NFC decoding; the 32-byte key
shape (Curve25519/Ed25519-compatible); contact-trust semantics (never auto-upgrade, T2 verify) which
match Meshtastic's TOFU-plus-verification direction; SX1262 + MIA-M10Q as a sound 2026 baseline;
RNode-modem mode for Reticulum; non-conductive case + spaced antennas (GNSS@12 / LoRa@6).

**Gaps (ranked):**
- **[Decision] Docs contradict + a locked decision is reversed** — README says Meshtastic;
  os-architecture-spec §0/§5 chose MeshCore and *explicitly avoided* Meshtastic (GPL-3); the mesh-
  comms-spec is built entirely on MeshCore. The "must do Meshtastic" requirement needs an ADR.
- **[High] Zero over-the-air Meshtastic interop** — wrong PHY (needs sync word **0x2B**, LongFast
  SF11/BW250/CR4:5, hashed region slot, 16-symbol preamble); no 16-byte cleartext header (dest4/
  sender4/id4/flags1/chan-hash1/next-hop1/relay1); no AES-CTR channel crypto; no protobuf `Data`
  envelope; no NODEINFO/POSITION broadcast (so stock nodes never list us); no managed-flood routing.
- **[High] Addressing mismatch** — our 6-byte hash `PeerId` + u64 MsgId must become a 32-bit `NodeNum`
  + u32 packet id; dedupe keyed on (from, id).
- **[High] Delivery state machine is in the wrong layer** — Meshtastic reliability lives in the router
  (ROUTING_APP acks, implicit acks, 3/5 retries, airtime-aware backoff). Our fixed 5 s × 3 app-layer
  retry on sub-1.1 kbps LongFast duplicates it and wastes airtime.
- **[High] Over-the-air trust is vacuous** — channel traffic is unauthenticated; `from` is forgeable
  by any channel-key holder, so `frame.from == transport.from` proves nothing. Only PKC DMs (known
  key) or 2.8 XEdDSA-signed broadcasts authenticate. DMs since 2.7.15 need PKI — our all-zero-pub TOFU
  contacts can't DM.
- **[High] No GNSS/radio/NFC HAL seams** — needed for position sharing and the GPS-disciplined clock.
- **[Med] Radio sharing isn't real** — `RadioArbiter` is a 9-line pass-through; Meshtastic/MeshCore/
  RNode/Armory need different modem params + sync words on one SX1262, so a PHY-profile owner must
  time-slice them.
- **[Med] Silicon currency** — SX1262 is fine (Meshtastic mainstream, SF5/6). **LR2021** ("LoRa Plus"
  Gen 4: LR-FHSS + 2.4 GHz, +22 dBm) is the successor but **Meshtastic hasn't merged support** (PR
  #10111 closed unmerged) — keep a pin-compatible footprint for later. **LR1110**-style integrated
  GNSS needs a cloud solver → unfit for offline use.
- **[Med] GNSS currency** — MAX-M10S is correct-class but too large (10.1×9.7 mm); use **MIA-M10Q**
  (4.5×4.5 mm, ~25 mW). Evaluate L1/L5 (u-blox F10/F11 ~7 mW `[unverified]`, Quectel LC29H) next rev.

**Path (agent recommendation):** protocol-level Meshtastic interop, **clean-room + MIT**, modelled on
the `espp/meshtastic` ESP-IDF component (hand-written protobuf, AES-CTR, NODEINFO/POSITION, region
slot algorithms; proven messaging a stock T-Deck on US LongFast). Keep it as one `MeshtasticAdapter`
behind `IMeshStack` alongside the sim and a later MeshCore/RNode adapter. **Do not** link GPL-3
firmware/protobufs or brand the product "Meshtastic" (registered trademark). Legal opinion advised
before shipping closed code — not legal advice.

**Antenna/coexistence (judgement, verify on bench):** a sub-GHz chip antenna on a ~40 mm ground, body-
loaded on a wrist, has poor efficiency (likely the dominant link-budget cost vs a T-Beam); carbon
case shields RF + the 13.56 MHz NFC coil (non-conductive body already required); watch GNSS L1
desense from LoRa +22 dBm TX (log C/N0 during TX).

---

## 4. Security / crypto

**Already SOTA (keep):** fail-closed defaults (T3/External on an omitted field; `max(claimed,
registered)`); T3 never auto-executes (202 before the handler, `Confirmed` the single path past it);
the single mint site (`confirmCommitted_`); the latch (challenge snapshot + immediate clear =
double-commit guard; physical-ness from `Source::Local` not args; trust re-checked at confirm;
Local-only `security.request`; injected time); the no-`open()` sealer interface with a loudly-labeled
non-crypto placeholder ("honest placeholders beat plausible fakes"); contact trust never downgraded by
an OTA re-sighting; volatile-write zeroize on lock; seal-only (device holds only the public key).

**Gaps (ranked):**
- **[High] Design the real sealer crypto before writing it** — stateless `seal(pub, pt)` must become
  epoch/segment-based (`beginSegment`/`append`/`closeSegment`), age-compatible output, **hybrid-PQ by
  default** (`mlkem768x25519`, age v1.3; ML-KEM-768 keygen/encap ~10 ms on S3). Sealed health/location
  exports are long-lived → harvest-now-decrypt-later targets. ~1.6 KB header/segment, not per record.
- **[High] Sealed log has no sender auth or integrity chain** — anyone with the public key can forge
  records; plain hashes miss tail-truncation. Add Ed25519 per-segment signatures + `H(prev)` chain +
  a final-record marker + a signed checkpoint anchored to the phone over BLE.
- **[High] HW root of trust unused** — ship **Secure Boot v2 (RSA-3072) + Flash Encryption** in
  Release; store keys behind the **HMAC peripheral** (eFuse blocks 4–9, never software-visible);
  attest via the **DS peripheral** (RSA-3072). Advisory **AR2026-005** (2026-06-10): voltage-fault AES
  key recovery on the S3 → prefer software ChaCha20-Poly1305 for long-lived keys over the HW AES block.
  (The S3 has **no** ECC/ECDSA peripheral or key manager — those are on C5/C6/P4.)
- **[High] "On-wrist = owner"** — a thief/official who wears the watch unlocks the latch. Require re-
  auth after wrist-loss (PIN/chord, or paired-phone/NFC-ring proximity), rate-limited.
- **[High] 48-bit `PeerId` keys the contact store** — 2^48 vanity-grind collision / TOFU poisoning;
  first-seen wins and a differing pub is silently ignored. Key on the **full 32-byte pubkey**, keep
  the 6-byte id for routing/display, raise a **key-change alert**, add a safety-number/SAS compare.
- **[High] Don't inherit MeshCore's weak on-air crypto** (AES-128-ECB, 2-byte HMAC truncation, key
  reuse, no PFS) — layer a Noise IK session + hash ratchet on top as untrusted transport.
- **[Med] `Source::Confirmed` is a plain enum** — forgeable by any wire-decoder/memory bug. Make it
  **unforgeable by construction**: no `source` field on the wire, ingress stamps External, mint
  `Confirmed` only through a move-only `ConfirmTicket` (friend of `SecurityService`) + a
  `Bus::dispatchConfirmed(ticket)`; fuzz the CBOR decoder.
- **[Med] Trust isn't a bus-level capability** — while Locked, T1/T2 Local commands still run. Cap the
  effective tier + deny data egress (USB/BLE/NFC) while Locked.
- **[Med] ConfigLock + sealed log are volatile/unauthenticated on flash** — reboot clears the RAM
  bool; XTS flash encryption has no integrity (image replay with `locked=false`). Persist ConfigLock
  as an HMAC-authenticated record + monotonic counter.
- **[Med] RNG hygiene** — confirm tokens use a fixed boot seed (0x9E3779B9); identity keys are
  deterministic splitmix64. Seed from the TRNG (RF on / `bootloader_random_enable()`); remove
  `Identity::deterministic` from production.
- **[Med] OTA privacy** — static PeerId/pubkey adverts, BLE address, Wi-Fi MAC are linkable. BLE RPAs
  (rotating IRK), per-session Wi-Fi MAC randomization in Armory, opt-in/stealth LoRa identity adverts.
- **[Low] PQ signatures / PQ secure boot** — S3 ROM secure boot is RSA-3072 only; no harvest-now risk
  for *authentication*, so crypto-agility (an algorithm-ID byte in every frame/card/segment), not
  urgency. Add app-level LMS/ML-DSA OTA checks if anything.
- **[verdict] No external SE for v1** — S3 built-ins cover "seized watch, no lab"; reserve an **SE050**
  footprint (the only SE with Ed25519/X25519) for the next board rev if the threat model grows to
  include a forensic lab.
- **[note] Duress wipe** — design as crypto-erase of an erasable KEK salt (the flash-encryption key is
  OTP, can't be erased); flag the real legal exposure (US DOJ charged a duress-PIN user, July 2026).

---

## 5. Hardware / platform

**Confirmed current (no change):** **ESP-IDF 6.1** and **LVGL 9.6.0** are both the latest stable as of
2026-11-04 (IDF 6.0 switched the default C library to Picolibc — add a build check). ESP32-S3R8 on the
T-Watch Ultra is the right Phase-1 platform; 410×502 AMOLED over QSPI is now the standard panel
(T-Watch Ultra / Waveshare / PineTime Pro); SX1262; BHI260AP smart-hub; DRV2605 family; ST25R3916 NFC;
MIA-M10Q/MAX-M10S GNSS; AXP2101 PMU; the simulator-first + HAL-seam structure (the right shape for
swapping parts later).

**Stay on ESP32-S3 for Phase 1 — do not re-target ESP32-P4.** The P4 has no radio (needs a companion
C6 over ESP-Hosted), wants a 380–430 mA supply, and ships in no watch; its MIPI-DSI benefit doesn't
help a QSPI panel. **ESP32-S31** (dual RISC-V 320 MHz, Wi-Fi 6, BLE 5.4, 802.15.4, LP core; mass
production 2026, IDF 6.1 "preview") is the one to watch for a later respin.

**BOM corrections vs the actual T-Watch Ultra dev board:** it has a **BHI260AP** (smart hub, not the
BMI270 I'd listed), **MIA-M10Q** GNSS (not MAX-M10S), an **1100 mAh** battery (not ~500), and **no
onboard PPG/temp/ALS/crown** — Phase 1 needs I²C breakouts for the biosensors and the crown stays
virtual.

**Part upgrades (ranked):**
- **[High] IMU → Bosch BHI360/BHI385 smart hub** (stay on BHI260AP for Phase 1 since it's on-board).
  Gait/step/activity/fusion run on the hub (8 µA standby, ~950 µA active) so the MCU sleeps. Fall
  detection is *not* a built-in algorithm → custom Fuser2 code. **Needs an event-driven `IMotionHub`
  seam** — the one change that alters the architecture, and it also benefits the dev board.
- **[High] PPG → ADI MAX86178** (PPG + single-lead ECG + BioZ) or MAX86176; MAX30101 is finger-
  oriented and dated for wrist use. Changes optical/ECG algorithms + electrode layout.
- **[Med] GNSS → u-blox F11** L1/L5 (~7 mW vs ~12 mW) when a watch-size module ships `[unverified]`.
- **[Med] PMU** — keep AXP2101 for Phase 1; evaluate Nordic **nPM1300** (600 nA IQ) for production.
- **[Low] Temp → TMP119** (0.08 °C, drop-in for TMP117); **Haptics → DRV2624** (closed-loop LRA);
  **Display → LTPO** panel for low-power always-on (production sourcing, not a hobbyist module).

**Alternative to cost for production (not Phase 1):** Nordic **nRF54** (wearable-biosensor class) +
Zephyr — only if the production MCU moves off Espressif; the HAL seam structure keeps that switch
cheap. Stay on ESP-IDF now (current; mature LVGL port + NimBLE).

---

## 6. Prioritized remediation roadmap

Ordered by leverage-per-cost. Each is a methodology cycle (spec → plan → SDD → whole-branch review →
fix wave → stacked PR) unless noted.

| # | Cycle | Why first | Decision needed? |
|---|-------|-----------|------------------|
| R1 | **Correctness-bug fixes** — RMSSD gap check (+ RR bounds); ODID offsets/carrier/message-types (bundled with the BleAdv service-data/addrType seam widening) | They produce *wrong data* today; small, high-value, mostly no new deps | No |
| R2 | **Seam widening** — richer `ISensorSource` (quality, 3-axis, heat flux, EDA), `BleAdv` (addrType, service-data, PHY), event-driven `IMotionHub`, and the missing HAL seams (IMU/PPG/temp/ALS/IGnss/IRadio/INfc/IPower) | Unblocks almost every other remediation; pure interface + sim work | No |
| R3 | **Security crypto design** (spec only, before any real crypto is written) — epoch/segment age-hybrid sealer, log signing+chain, `ConfirmTicket` unforgeability, HW-root-of-trust plan, re-auth-after-wrist-loss, full-pubkey contacts | Reshapes still-unwritten crypto while it's cheapest; hardens the keystone | No (design); ship later |
| R4 | **Wellness SOTA** — nightly/z-score baseline, sigmoid ECTemp + re-init, illness/readiness z-scores + persistence, fall-detection v2, cadence | Depends on R2 seam; biggest user-facing accuracy gain | No |
| R5 | **Armory SOTA** — TrackerWatch (DULT/FMDN/Find My), real Flock signatures + confidence, randomized-MAC fingerprinting, pcap framer fix (linktype 201) + pcapng option | Depends on R2 seam | No |
| R6 | **Meshtastic interop** — ADR first, then clean-room MIT `MeshtasticAdapter` (PHY/header/protobuf/AES-CTR/PKC/router), NodeDb, PositionService | Biggest effort; **reverses a locked decision + licence/trademark angle** | **Yes — direction + legal** |
| R7 | **Hardware reconciliation** — update the component list & PCB spec to the corrected BOM + part upgrades; the Rev C decisions | Informs the next board spin | Partly (user priorities) |

---

## 7. Sources & caveats

Each domain report carries its own inline citations (primary specs fetched directly: age releases,
Espressif AR2026-005 + security docs, tcpdump linktypes, opendroneid.h, Meshtastic protobufs/docs,
DULT draft; many other figures from distributor/press/secondary pages). Items the agents flagged
`[unverified]` — the ODID BLE carrier constants, several tracker company-id/UUID values, the F11
power figure and watch-module availability, LR1121 GNSS absence, ATECC608B curve support, ML-KEM
timings, and all antenna-coexistence numbers — must be confirmed against a primary datasheet/spec
before they enter code or a battery budget. This document is a point-in-time map; the repo + open PRs
remain authoritative.
