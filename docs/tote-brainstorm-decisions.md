# TOTE — brainstorming decision record (handoff)

**Status:** brainstorming complete; **formal design doc NOT yet written**. Nothing built.
**Date:** 2026-11-29. **Origin branch:** `tote` (off `docs/after-mesh-availability`, i.e. `main` + one docs commit).
**Gate:** the next session writes the full design doc, runs the builder-check, and gets owner
approval **before any code** (brainstorming hard gate). This file is the input to that doc.

## What TOTE is

A **personal, non-commercial** spin-off of TOTEM. The owner decided to drop the commercial/wellness
framing here and build the thing he'd actually want: a **wrist-worn, own-gear RF security multitool**
that both **receives and transmits**, paired with **sEMG gesture control**. Goal in his words:
"a really powerful watch that does a lot of TX and RX… compete with the best."

North Star device: **HaleHound-CYD** (open-source ESP32 "Cheap Yellow Display" offensive-security
toolkit, 40+ modules). TOTE aims to rival its catalog, on a watch, with a sealed audit log and a
gesture-confirmed authorization latch that no Flipper-/HaleHound-class tool has.

## Hardware basis

Not the LilyGO **T-MixRF** module itself (that's a 5 V dev expansion board), but its **chips**
integrated onto a TOTE board, plus the ESP32-S3's own radio:

| Chip | Role | Bands |
|---|---|---|
| ESP32-S3 (internal) | Wi-Fi + BLE | 2.4 GHz only |
| LR1121 | LoRa/FSK mesh | 150–960 MHz, 2.4 GHz |
| CC1101 | sub-GHz capture/replay/spectrum | 300–348 / 387–464 / 779–928 (315/433/868/915) |
| nRF24L01 | 2.4 GHz test | 2.400–2.525 GHz |
| ST25R3916 | 13.56 MHz NFC | read/write/clone/emulate |
| MIA-M10Q (existing) | GNSS | 1.575 GHz |

Official repo for pinout/schematic: `github.com/Xinyuan-LilyGO/T-MixRF` (README + `examples/rf_test/pin.h`
read 2026-11-25; store page was rate-limited, price/stock unverified). Earlier parts note:
`docs/sessions/2026-11-25-t-mixrf-look.md`.

## Feature catalog (build full, up front — owner's call)

Mapped from HaleHound, split by the line that **is** the design:

**RX / detection — no gate, no ceiling.** Wi-Fi + BLE survey, EAPOL/PMKID + handshake capture (own
nets), probe sniff, sub-GHz RX + spectrum, NFC read, wardriving GPS, the existing Armory watchlist.
**Drone = Remote ID / Open Drone ID detection** (already have DroneWatch) and **skimmer = spotting
rogue BLE / sub-GHz skimmers** are *inherently detect-only* (no own-gear target to transmit at), so
they live here and need no authorization.

**TX / active — own gear only, gated.** Sub-GHz replay of *your* remotes, Wi-Fi deauth of *your*
networks, beacon/Karma test frames, BLE/nRF24 test frames, NFC emulate/clone of *your* cards. Every
TX routes through the **Ferrum T3 latch + gesture-confirmed liveness + sealed log + duty-bounded
session + auto-abort on removal** (the arch spec's Tier-A, previously stubbed as `armory.self_test`).

## Gesture layer (phase 2, after the RF catalog)

Re-home the **`think2watch/`** Python sEMG pipeline (currently on `worktree-totem-firmware-phase0`
and mirrored on `cursor/*` branches): windowing, feature extraction, gesture classifier, sim/bridge
sources. Built on Meta's open **generic-neuromotor-interface** (streaming, generic across users, 4–6 M
params). Design a firmware **`IGestureSource`** seam it can drive. The gesture is **not decoration** —
it's the eyes-free control surface *and* the liveness proof / arm signal the TX gate already wants.

## Architecture decision

Build **sim-first** in the existing core/HAL/service/bus pattern: a unified **`IRfTool`** seam with
**`IRadioSource`/`IRadioSink`** behind fakes, TDD on desktop; TX commands route through the Ferrum T3
dispatch gate. **Rejected:** grafting HaleHound's Arduino/GPL code in — it fights the clean
core / sealed-log / Ferrum model. Physical partition (see below) binds late; firmware is agnostic.

## Hardware fit (analysis only — board layout & parts are the OWNER's call)

**The blocker is antenna coexistence, not space.** Up to **six RF front-ends, three in 2.4 GHz**
(ESP32, nRF24, LR1121-2.4), on a wrist-loaded ~40 mm non-conductive ground. Rev-B §10 already flags
*four* antennas as the headline risk; this doubles it. Concurrency is self-defeating → extend the
existing `RadioArbiter` time-slicing. Power: Wi-Fi promiscuous ~95 mA + TX bursts on a watch cell =
hours. Form options:

- **A — all-in-watch:** crammable but a bad slim watch; worst RF + battery.
- **B — watch + detachable RF pod (CARRIED as planning assumption):** watch keeps ESP32-S3, display,
  gesture/EMG band, mesh, GNSS, NFC; a clip-on / band pod carries the offensive sub-GHz/nRF24 chips,
  their antennas, and its own battery, over a short link. Mirrors the sEMG device's own band+capsule
  split; best isolation; TX physically lives in the pod — clean story for the authorization gate.
- **C — watch + pocket companion:** easiest RF, least elegant.

## Open decisions for the owner (carry into the next session)

1. **Form factor:** confirm **B** (watch + RF pod) vs A / C.
2. **Wellness:** drop all of `core/wellness`, or **keep fall/gait** (safety)? (Currently proposing keep fall/gait.)
3. **Repo visibility:** TOTE's design now documents **active/TX offensive tooling on the PUBLIC repo**.
   OK as-is, or move TOTE to a private remote?
4. **Scope confirm:** full HaleHound-scale catalog first, gestures second (owner chose this).

## Guardrails baked in (non-negotiable)

Own-gear / authorized only. Drone + skimmer stay **detection-only**. All TX gated + logged + duty-bounded.
Wire formats/constants need a cited source (repo rule). Regulatory compliance (FCC/CE, band/duty) is the owner's.
