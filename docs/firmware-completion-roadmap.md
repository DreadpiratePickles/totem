# TOTEM — Road to Complete (vision → done)

> Updated 2026-11-08: the case is now **square** with a 480×480 square AMOLED (see `docs/display-square-panel-selection.md`); "tonneau" below is the original vision wording.
>
> Written 2026-11-04. The full map of everything between today's state and a **complete TOTEM firmware
> that matches the vision**: an open-hardware, off-grid, privacy-first neuromotor-wellness smartwatch in
> a Richard-Mille-style tonneau case. Today everything is **simulator-first** (desktop CMake + GoogleTest,
> fake HAL); "complete" means that firmware drives real hardware, at 2026 bleeding-edge, as the product.
> Items marked **(vision gate)** are where "complete" depends on your call — see §9.

## 0. The vision, stated plainly
A wrist device that:
- **Runs off-grid** — long-range **LoRa mesh (MeshCore, MIT; Reticulum via RNode)** + **GPS**, no
  cloud dependency. Not Meshtastic — see `docs/adr/0001-mesh-stack.md`.
- **Senses wellness** — HR/HRV, core-temp & thermal strain, readiness, illness, fall/gait — on-device,
  private, explicitly non-medical.
- **Does RF situational awareness** (Armory / OUI-Spy) — passive detection of trackers, drones,
  surveillance cameras, BLE/Wi-Fi devices, + PCAP capture.
- **Is secure & private by design** — capability-tier bus, physical-confirm latch, sealed logs (no
  on-device decrypt), duress wipe, hardware root of trust, post-quantum-ready crypto.
- **Eventually senses neuromotor/EMG intent** — the deferred differentiator and the product's namesake.
- Is **cutting-edge** throughout, has a **web companion**, and ships as **real hardware** (Rev C PCB,
  square enclosure).

"Complete" = all of the above, real, on hardware, matching this vision.

## 0a. Decided scope (2026-11-04)
The user set the finish line for *this* effort:
- **Finish line = simulator feature-complete + 2026-SOTA (Workstream A only).** Stop before hardware
  bring-up. My "done" = **R2→R7 + the Web companion**, all simulator-first.
- **Neuromotor / EMG = v2** — stays deferred behind `IInputSource`; not in this scope (Workstream E).
- **Web companion = in scope** (part of complete).
- **Physical hardware (PCB / enclosure / fab) = the user drives it.** Workstreams C (hardware bring-up)
  and D (industrial design) are **out of my scope**; the Rev C/enclosure work is theirs. I keep the
  HAL seams clean so their hardware can drop in.
- Corollary: Workstream B ("make placeholders real") is in scope **only where it runs and is tested in
  the desktop sim** (e.g. real age/X25519 crypto, the mesh wire codec). Anything needing silicon
  (eFuse/secure-boot/DS-peripheral provisioning, real radios/sensors) is hardware = out of this scope.

---

## 1. Current state (what's done)
- **Architecture**: three layers (HAL / services on the Ferrum capability-tier bus / LVGL UI), all
  simulator-first and TDD'd. 380 tests green.
- **Features in simulation**: platform/Phase-0, Mesh (own wire format), Armory detection + PCAP,
  Wellness (ECTemp/PSI/readiness/illness/fall-gait), Security-vault (latch + sealed log placeholder),
  Design system.
- **A 2026 SOTA audit** (`docs/sota-audit-2026-11-04.md`) with a 7-cycle remediation roadmap (R1–R7).
  R1 shipped; R2 (seam widening) underway.
- **Hardware design**: Rev B KiCad (tonneau board + sensor flex) on `dalia`; `docs/pcb-design-spec-revB.md`.
- **Trunk/flow**: `dalia` is the integration branch, hourly checkpoints, flashback tags.

## 2. Workstream A — Finish the simulator build: feature-complete + cutting-edge
The current track. Gets the firmware **feature-complete and SOTA in simulation** (still fake HAL).
- **R2** seam widening — richer sensor/RF seams + `IMotionHub`. *(in progress)*
- **R3** security-crypto **design** — age-hybrid-PQ sealer, log signing+chain, unforgeable
  `ConfirmTicket`, HW-root-of-trust plan, re-auth-after-wrist-loss, full-pubkey contacts.
- **R4** wellness SOTA — nightly z-score baseline, sigmoid ECTemp, illness/readiness persistence,
  fall-detection v2, cadence.
- **R5** armory SOTA — TrackerWatch (DULT/FMDN/Find My), real Flock signatures, MAC-rand
  fingerprinting, correct ODID (offsets+carrier), pcap framer fix + pcapng.
- **R6** mesh direction — **RESOLVED (2026-11-05, `docs/adr/0001-mesh-stack.md`): keep MeshCore (MIT)
  + Reticulum via RNode, NOT Meshtastic.** Deliverable is the ADR + README/doc reconciliation + making
  `RadioArbiter` real (on-watch radio-mode arbitration), all sim-testable. The Meshtastic OTA codec is
  explicitly out of scope (GPL-3 + trademark).
- **R7** hardware/BOM reconciliation — **DONE (2026-11-05): `docs/hardware-bom-reconciliation.md`**
  distinguishes the three hardware targets, records the confirmed T-Watch-Ultra dev-board facts
  (BHI260AP, MIA-M10Q, 1100 mAh, no onboard biosensors), and lists the ranked Rev-C part-upgrade
  candidates **pending the owner's priorities** (hardware is owner-driven). No firmware/sim change.
- **R8 Web companion** (the last original feature spec) — Web BLE/Serial app: settings, face editor,
  decrypt sealed logs, download pcaps, flashing. **DONE** — shipped as R8a (codec core), R8b (face +
  settings), R8c (bus wire codec + Serial/BLE transports), R8d (esptool-js flashing). Host-tested
  (Node 37/37); real device I/O is the only hardware-phase piece. See `web/` and
  `docs/firmware-web-companion-spec.md`.

> **Simulator milestone COMPLETE (2026-11-05).** Workstream A (simulator feature-complete + 2026-SOTA)
> is done: R1–R7 remediation + the full web companion, plus a whole-codebase security audit. C++
> 462/462, Node 37/37, all on `dalia`; `main` remains at `2f87f3f` pending the owner's go-ahead to
> promote. Remaining is owner-driven: the Rev-C hardware part selections (R7) and physical bring-up.

## 3. Workstream B — Make the placeholders real (still host-testable)
Replace labeled stand-ins with real implementations, unit-tested on the desktop before hardware.
- **Real crypto**: sealer = X25519 + XChaCha20-Poly1305, age-compatible, hybrid ML-KEM
  (monocypher + mlkem-native); real Ed25519/X25519 identity from the TRNG; Noise-IK sessions + hash
  ratchet for mesh E2E. Replaces `SimSealer`, the FNV/splitmix peer-id, deterministic keys.
- **Real MeshCore adapter**: the `MeshCoreAdapter` behind `IMeshStack` on the SX1262 (hardware phase),
  per `docs/adr/0001-mesh-stack.md`. (No Meshtastic codec — superseded by that ADR.)
- **Real algorithms on real data shapes**: wire R4/R5's algorithms to the widened seams.

## 4. Workstream C — Hardware bring-up (Phase 1 T-Watch Ultra → Rev C)
Replace the fake HAL with real drivers behind every seam; this is where "simulator-first" pays off.
- **Real HAL drivers**: display (AMOLED/QSPI, CO5300-class), touch (CST9217), crown, haptics (DRV2605),
  `IMotionHub` (BHI260AP/BHI360 + custom fall Fuser2), `ISensorSource` (PPG, temp, ALS, baro, EDA,
  heat-flux over I²C), `IScanSource` (ESP32 promiscuous BLE/Wi-Fi), `ICaptureSource`, **`IRadio`**
  (SX1262 LoRa), **`IGnss`** (u-blox), **`INfc`** (ST25R3916), **`IPower`** (AXP2101 fuel gauge).
- **ESP-IDF app**: FreeRTOS tasking, power states & deep sleep, wake sources, radio coexistence /
  `RadioArbiter` time-slicing, watchdog, the real `IBoard`.
- **Hardware root of trust provisioning**: Secure Boot v2 + Flash Encryption (Release), eFuse HMAC/DS
  keys, OTA anti-rollback — from R3's design.
- **Transports & lifecycle**: USB-CDC, OTA updates, duress/panic wipe (crypto-erase).
- **On-device validation**: confirm the SOTA algorithms (ECTemp, HRV, fall) against the sim goldens on
  real sensor data.

## 5. Workstream D — Hardware & industrial design (the physical watch) **(vision gate)**
- **Rev C PCB** from Rev B: part upgrades (BHI360, MAX86178, MIA-M10Q, TMP119, nPM1300?), the four-
  antenna coexistence problem (LoRa + GPS + BLE/Wi-Fi + NFC) in a **non-conductive** square case.
- **Enclosure**: square case (was tonneau; see `docs/display-square-panel-selection.md`), sapphire crystal, rotary crown + side buttons, vented strap, water seal.
- **Power**: ~1100 mAh curved cell, USB-C + optional Qi.
- **RF bring-up**: antenna efficiency on a wrist-loaded ~40 mm ground, GNSS desense during LoRa TX.
- **Regulatory**: FCC/CE, LoRa regional bands/duty cycle, Remote-ID rules (we only *receive*).

## 6. Workstream E — The neuromotor / EMG frontier **(vision gate — the namesake)**
Currently deferred behind the `IInputSource` seam. To match the full vision it needs its own
research → spec → plan → build arc: EMG sensing + signal processing + gesture/intent decoding, then an
`IInputSource` implementation that drops into the existing UI input path with no service rewrite.

## 7. Workstream F — Product experience
- **Watch faces** (incl. the RM skeleton aesthetic) + UI polish, settings, onboarding, notifications.
- **Battery-life tuning** and real-world field testing.
- **Accessibility & copy**, the non-medical framing enforced in UI text.

## 8. Cross-cutting engineering
- **CI** (the repo has none): run the sim suite on every push; later hardware-in-the-loop.
- **On-device integration/system tests** beyond unit tests.
- **Docs**: keep the knowledge base + specs current; user documentation.
- **Security review / threat-model validation**; consider an external audit before shipping anything
  that stores real personal data.

## 9. Vision gates — where "complete" depends on your call
1. **End target.** Is "complete" = (a) simulator feature-complete + SOTA, (b) running great on the
   T-Watch Ultra dev board, or (c) a fabricated Rev C watch in an RM enclosure? This sets the finish line
   (Workstreams A → C → D).
2. **EMG / neuromotor** (§6): part of v1, or a clearly-labeled "v2 after the rest ships"? It's the
   namesake but also the largest research unknown.
3. **Web companion** (§2): in scope for complete, or optional?
4. **Mesh stack** (R6): **RESOLVED 2026-11-05** — keep MeshCore (MIT) + Reticulum via RNode, not
   Meshtastic (`docs/adr/0001-mesh-stack.md`).
5. **Hardware fabrication** (§5): are you driving the PCB/enclosure/manufacturing, or is my scope the
   firmware + its HAL drivers, stopping at "runs on real silicon"?

## 10. Suggested sequence to "complete"
1. **Finish Workstream A** (R2→R7 + web companion) — the hourly loop is already doing this. Firmware is
   then feature-complete + SOTA in sim.
2. **Workstream B** — make crypto/mesh/algorithms real, still host-tested.
3. **Workstream C** — bring up the T-Watch Ultra: real HAL, real radios/sensors, on-device validation.
4. **Workstream D** (if fabricating) — Rev C + enclosure, in parallel with C once the dev board is proven.
5. **Workstream E** — the EMG arc, when the rest is stable.
6. **F + cross-cutting** continuously.

Each step stays simulator-first where it can, FF-merges to `dalia` green, and tags a checkpoint.
