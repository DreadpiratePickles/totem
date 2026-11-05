# Hardware BOM reconciliation (R7)

**Status:** reconciliation of record, 2026-11-05. Factual corrections are applied here; the
Rev-C part-upgrade **selections are decisions pending the owner's priorities** (hardware is
owner-driven). Source: the 2026-11-04 SOTA audit §5 (`docs/sota-audit-2026-11-04.md`).

This project has **three distinct hardware targets**, each with its own internally-consistent BOM.
They were being conflated; this note is the single place that distinguishes them and records the
confirmed corrections, so the per-target specs do not have to be rewritten against each other:

| Target | Doc | What it is |
|---|---|---|
| **Phase-1 dev board** | (this note) | The **LilyGo T-Watch Ultra** (ESP32-S3R8) used to bring up firmware before any custom board exists. |
| **Custom board Rev A** | `docs/pcb-design-spec.md` | "WRAITH" custom tonneau PCB, discrete-sensor design intent. |
| **Custom board Rev B** | `docs/pcb-design-spec-revB.md` | Later custom revision (MIA-M10Q, nPM1300, ADS1220/AFE4500, ST25R3916). |
| **Breakout prototype** | `docs/prototype-bom.md` | SparkFun/Adafruit Qwiic breakout shopping list (an alternative to the dev board). |

The custom-board and breakout specs are **not wrong** — they describe their own targets. The
corrections below are specifically about **what the T-Watch Ultra dev board actually is**, which the
earlier text misstated.

## 1. Confirmed Phase-1 dev-board (T-Watch Ultra) facts

Verified against the actual board in the audit (treat as corrections to any doc that implied the dev
board matched the custom Rev-A BOM):

- **IMU: Bosch BHI260AP** (programmable smart-hub, 6-axis + Fuser2), **not BMI270.** Gait / step /
  activity / fusion run on the hub so the MCU can sleep; **fall detection is not a built-in hub
  algorithm** and stays custom firmware (our `FallGait`). This is the one correction that has an
  architectural echo: it wants an **event-driven `IMotionHub` seam** (already present in the sim as
  `core/hal/sim_motion_hub.*`).
- **GNSS: u-blox MIA-M10Q** (4.5 × 4.5 mm), **not MAX-M10S** (10.1 × 9.7 mm — correct class but too
  large for a watch).
- **Battery: ~1100 mAh**, not the ~500 mAh the custom Rev-A draft assumed.
- **No onboard PPG / skin-temp / ambient-light / physical crown.** Phase-1 wellness bring-up needs
  **I²C breakouts** for the biosensors, and the **crown stays virtual** (touch/gesture) until the
  custom board adds one.

Platform notes carried from the audit (no change, recorded here so they live with the BOM):

- **Stay on ESP32-S3 for Phase 1** — do **not** re-target ESP32-P4 (no radio, 380–430 mA supply, no
  watch form factor). **ESP32-S31** (dual RISC-V 320 MHz, Wi-Fi 6, BLE 5.4, 802.15.4) is the part to
  watch for a later respin.
- **Build check:** ESP-IDF 6.0+ switched the default C library to **Picolibc** — add a build-time
  check when the firmware moves onto IDF on real silicon.

## 2. Rev-C part-upgrade candidates — DECISIONS PENDING OWNER

Ranked recommendations from the audit. **None is selected here**; each is the owner's call against
cost, sourcing and Phase-1/production priorities. Listed so the next board spin has them in one place.

| Rank | Area | Candidate | Why | Verification |
|---|---|---|---|---|
| High | IMU | **Bosch BHI360 / BHI385** smart hub | On-hub gait/step/activity/fusion (8 µA standby, ~950 µA active); MCU sleeps. Stay on **BHI260AP for Phase 1** (it is on the dev board). | Confirmed part class |
| High | PPG/ECG | **ADI MAX86178** (PPG + single-lead ECG + BioZ) or MAX86176 | MAX30101 is finger-oriented and dated for wrist use; changes optical/ECG algorithms + electrode layout. | Confirmed part |
| Med | GNSS | **u-blox F11** (L1/L5, ~7 mW vs ~12 mW) | Dual-band accuracy at lower power **when a watch-size module ships**. | `[unverified]` module availability |
| Med | PMU | **Nordic nPM1300** (600 nA IQ) | Production power; keep **AXP2101 for Phase 1**. | Confirmed part |
| Low | Temp | **TMP119** (0.08 °C) | Drop-in for TMP117. | Confirmed part |
| Low | Haptics | **DRV2624** (closed-loop LRA) | Closed-loop vs open-loop DRV2605. | Confirmed part |
| Low | Display | **LTPO** panel | Low-power always-on; production sourcing, not a hobbyist module. | Production-sourcing item |

**Production-only alternative (not Phase 1):** Nordic **nRF54** + Zephyr, only if the production MCU
moves off Espressif — the HAL-seam structure keeps that switch cheap. **Stay on ESP-IDF now.**

## 3. What this does and does not change

- **Does not** touch firmware or the simulator — the HAL seams (`IMotionHub`, `ISensorSource`, the
  IMU/PPG/temp/ALS/GNSS/radio/NFC/power interfaces) already isolate the code from any of these part
  choices, which is the whole point of the simulator-first structure.
- **Does not** rewrite the Rev-A / Rev-B / breakout specs — they remain valid for their own targets.
- **Does** give hardware bring-up a single, honest source for the dev-board reality and the pending
  Rev-C decisions, so firmware brought up on the T-Watch Ultra targets the right parts (BHI260AP via
  `IMotionHub`, I²C biosensor breakouts, virtual crown).
