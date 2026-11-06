# Firmware ↔ hardware feasibility (will the software run on the board?)

**Date:** 2026-11-05. **Scope:** does the simulator-complete firmware map onto the TOTEM Rev B PCB,
and what stands between here and "it runs on silicon." Sources: `firmware/` (core/boards/app),
`hardware/gen/design_totem.py` (the board's source of truth), the Rev B spec, and
`docs/hardware-bom-reconciliation.md`. This is an analysis of record, not a claim that anything has
run on hardware — nothing has.

## Verdict

**Not yet — and that is expected, but there is one genuine design contradiction to resolve.**

1. The firmware's **logic** is proven in the simulator (C++ 462/462 tests) and is cleanly
   seam-isolated: every hardware touchpoint is a pure interface with a sim-only fake behind it.
2. **It cannot run on the Rev B board as drawn**, for two structural reasons, neither surprising:
   - **[BLOCKING] Memory shortfall.** The board's module is **ESP32-S3-MINI-1-N4R2 = 2 MB PSRAM /
     4 MB flash**. The firmware's two 2 MiB capture buffers need **4 MiB of PSRAM by themselves**,
     and the architecture spec targets **8 MB**. 2 MB is not enough; this must be decided (§3).
   - **[EXPECTED] The hardware driver layer does not exist.** Every seam (display, touch, haptics,
     IMU, sensors, scan, capture, LoRa, GNSS, NFC, power) has only a sim fake; GNSS/NFC/power have
     no interface yet. This is the documented Workstream C and is the bulk of bring-up (§2).
3. A third item is a **security must-fix** before any device holds real data: the live
   `SecurityService` is wired to the toy `SimSealer`, not the real crypto (§5).

So "will the software work on the hardware" = *the logic will; the board needs a memory decision and
is not fab-ready; and essentially none of the hardware-facing code is written yet.* The clean seam
structure is exactly what makes that remaining work drop-in rather than a rewrite.

## 1. Traceability — every firmware hardware need vs. what the board provides

Legend: ✅ board provides it · ⚠️ provided but unproven/placeholder · ❌ gap · 🔌 firmware seam is
**sim-only** (no real driver exists).

| Firmware need (seam) | Board provision (Rev B) | Status |
|---|---|---|
| Display `IDisplay` — 410×502 QSPI AMOLED | QSPI pins + 24-pin FPC; controller is on the panel (CO5300/SH8601-class) | ⚠️🔌 FPC pinout generic, no driver, frame rate unmeasured |
| Touch `ITouch` (I²C) | CST9217-class on panel; INT=IO40, RST=IO41 | ⚠️🔌 no driver |
| Haptics `IHaptics` | DRV2605L (I²C) | ✅🔌 no driver |
| Motion `IMotionHub` — 6-axis + hub | **BHI260AP** (SPI, CS=IO38) | ⚠️🔌 **placeholder IC**; no driver; FallGait not yet migrated to hub events |
| Wellness `ISensorSource` — PPG/ECG/EDA, temp, ALS, baro, heat-flux | **AFE4500** (PPG+EDA/ECG, flex), 2× **TMP117** (0x48/0x49), **ADS1220** (heat-flux). **No ALS. No barometer.** | ⚠️❌🔌 AFE is a **placeholder**; **ALS and baro absent** though the seam lists them; no drivers |
| Scan `IScanSource` — promiscuous BLE + 2.4 GHz Wi-Fi | ESP32-S3 in-module radio | 🔌 no driver (NimBLE + Wi-Fi promiscuous) |
| Capture `ICaptureSource` — monitor mode | same radio | 🔌 no driver |
| Mesh `IMeshStack` — LoRa | **SX1262** (SPI, NSS=IO10, BUSY=IO15, DIO1=IO14, RST=IO16) + TCXO + BGS12 RF switch | ✅🔌 wiring complete; no MeshCore driver; RF match **TBD** |
| GNSS | **MAX-M10S** (I²C) standing in for **MIA-M10Q** | ⚠️🔌 **no `IGnss` interface in firmware at all** |
| NFC | **ST25R3916** (SPI, CS=IO21) via ST25R3911B stand-in | ⚠️🔌 **no `INfc` interface**; "tap" is a keypress today |
| Power `IPower` / fuel gauge | **nPM1300** PMU (I²C) | ⚠️🔌 **placeholder IC**; `PowerService` is a data model with a hard-coded 300 mAh and no gauge |
| Storage | 4 GB SD-NAND (SPI, CS=IO17) | ✅🔌 no driver; sealed-log/SD persistence is design-only |
| Crown | **none** — three SMD buttons; crown virtual | ✅ consistent (firmware treats crown as virtual) |
| Clock `IClock` | MCU timer + PCF85063A RTC | ✅🔌 sim uses wall-clock |
| Crypto | runs on MCU (Monocypher) | ✅ **real** — the one genuinely HW-ready component |
| TRNG / secure boot / key storage | ESP32-S3 eFuse/DS/TRNG | ❌ design-only; identity keys are deterministic test keys today |

## 2. The driver layer (Workstream C) — the bulk of bring-up

No ESP-IDF/Espressif/radio/sensor driver exists anywhere in-tree; the firmware is explicitly a
host-build skeleton (`firmware/README.md`). Each seam needs a real implementation on ESP-IDF v6.1:
display (CO5300 QSPI), touch (CST9217), haptics (DRV2605), `IMotionHub` (BHI260AP SPI), `ISensorSource`
(AFE4500 + TMP117 + ADS1220 over SPI/I²C), `IScanSource`/`ICaptureSource` (NimBLE + Wi-Fi promiscuous),
the LoRa MeshCore adapter (SX1262), plus **new** `IGnss`, `INfc`, `IPower` interfaces + drivers. The
payoff of simulator-first is that these drop in behind the existing seams without touching services —
but none is written, so today the firmware cannot read a sensor, light a pixel, or send a packet on
real hardware.

## 3. Resource fit — the blocking memory decision

Target vs. board: the architecture spec wants **8 MB PSRAM / 16 MB flash**; the Rev B module is
**N4R2 = 2 MB / 4 MB**. The module choice was deliberate (quad-PSRAM frees IO33–37 for the PDM mic and
the AFE control lines), so this is a real trade, not an oversight.

PSRAM demand (all PSRAM-bound):
- **Capture: 2 × 2 MiB = 4 MiB** (`CaptureService` owns a Wi-Fi and a BLE ring, `kDefaultMaxBytes =
  2 MiB` each) — **already 2× the N4R2's whole PSRAM.**
- LVGL heap 256 KiB + a not-yet-allocated ~412 KiB full framebuffer (410×502×2).
- Detection tables (6 submodes × 256 rows), contact/conversation stores (256 each), dedup sets.

**Conclusion: the firmware as-sized does not fit 2 MB PSRAM.** Resolve by either:
- **(a) Bigger module** — an 8 MB-PSRAM part. Octal PSRAM needs IO33–37, which collide with the mic +
  AFE lines, so this means a WROOM-1-class module (more pins, larger footprint) and a floorplan
  rework, or a bare S3 + octal PSRAM. This is the path that matches the firmware's own spec.
- **(b) Shrink the firmware to fit 2 MB** — one capture ring instead of two and/or a smaller cap
  (e.g. 512 KiB), a banded framebuffer only (already the case), trimmed LVGL heap. Keeps the small
  module but caps the capture feature.

Flash: 4 MB is tight for app + LVGL assets + dual-OTA + NVS + the sealed-log/config partitions; the
16 MB target is the comfortable choice. The module decision above should settle flash too.

SRAM (~512 KB internal) is the other pressure point — LVGL heap and driver DMA buffers compete here
regardless of PSRAM size; only measurable once an ESP-IDF build exists.

## 4. Timing / real-time risks (only provable on silicon)

- **410×502 QSPI LVGL frame rate is unmeasured** — the single biggest unknown; the SDL sim hides all
  real flush cost. Measure on the T-Watch Ultra first.
- **Shared SPI bus** carries LoRa + NFC + SD-NAND + IMU; the flex AFE/ADS add more. Check the AFE
  sample-timing budget against LoRa TX bursts (Rev B spec §10 flags this).
- **One 2.4 GHz radio, 300 ms dwell** — a device in the other band is invisible for up to ~300 ms
  (detection latency, not a crash).
- **Single-threaded sim loop → FreeRTOS tasks**: every service tick assumes it finishes within a
  frame; on-device that budget is shared with radio IRQs and LVGL flush. The Ferrum bus dispatch is
  synchronous/in-loop today.
- **Crypto on the S3**: `RealSealer` does a fresh X25519 + 2× BLAKE2b per record; the crypto spec
  already plans per-segment framing to amortize this.

## 5. Security must-fix before a real device

The live `SecurityService` is wired to **`SimSealer`** ("NOT CRYPTOGRAPHY … NEVER ship"), not the
tested `RealSealer`; identity keys are deterministic test keys; the TRNG seed, secure boot, flash
encryption and key storage are design-only. Wiring `RealSealer` + a TRNG-seeded identity is a
prerequisite before any hardware build holds real user data.

## 6. Board fab-readiness gaps

Before the Rev B board can be fabricated: replace the **3 placeholder ICs** (BHI260AP, nPM1300,
AFE4500) with datasheet symbols/footprints; swap the library stand-ins (MAX-M10S→MIA-M10Q,
ST25R3911B→ST25R3916, the ESP32-S2 mechanical footprint→the real S3-MINI land pattern); fill every
**TBD** RF value (LoRa PA/LNA/antenna match, GNSS match, NFC filter/match, PMU VSET resistors) from
vendor reference designs; and **run ERC + DRC** (not yet run — KiCad 7 CLI lacks them). Plus the open
risks in Rev B spec §10 (antenna performance in a metal-free tonneau, AFE EDA pinning, panel FPC
pinout, shared-SPI link budget, regulatory for the bare SX1262 + NFC reader).

## 7. Path to "the software runs on the hardware"

Owner-gated decisions first, then work:
1. **Decide the module / memory** (§3a vs §3b). This gates both the board floorplan and the firmware
   capture sizing. *Blocking.*
2. **Pick the Rev-C part finalizations** (`docs/hardware-bom-reconciliation.md` §2) and replace the
   placeholders / stand-ins; fill TBD RF; run ERC/DRC. → board fab-ready.
3. **Bring up on the T-Watch Ultra dev board first** (it already has 8 MB/16 MB): build the firmware
   for ESP-IDF v6.1, write the HAL drivers behind each seam one at a time (display → input → radio →
   sensors), and measure the QSPI frame rate and SPI/radio timing. This proves the software on real
   silicon *before* committing the custom board.
4. **Wire the real security path** (`RealSealer` + TRNG identity) as part of bring-up.
5. **Fabricate and bring up the custom Rev C board**, port the validated drivers, close the timing/
   power/antenna risks on the bench.

Steps 1–2 are decisions + hardware work (owner-driven); step 3 is where "simulator-first pays off."
Until step 3 produces a measured ESP-IDF build, "the software runs on the hardware" remains unproven
by construction — but nothing in the firmware's structure blocks it, and this document is the map.
