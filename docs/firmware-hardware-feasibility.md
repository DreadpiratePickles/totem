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
   - **[RESOLVED 2026-11-05] Memory.** The owner confirmed the target is **ESP32-S3R8 — 8 MB octal
     PSRAM / 16 MB flash** (the Rev B netlist's N4R2 module is superseded). This matches the
     firmware's own target, so the 2×2 MiB capture rings + framebuffer + LVGL heap fit. **Caveat:**
     octal PSRAM reclaims **IO33–IO37**, where the Rev B design placed the PDM mic (IO33/34) and the
     AFE control lines (AFE_INT IO36, AFE_CS IO37); those four pins must be reassigned and re-routed,
     and the module changes from MINI-1 to a WROOM-1-N16R8-class part (or bare S3R8 + octal PSRAM).
     See §3.
   - **[EXPECTED] The hardware driver layer does not exist.** Every seam (display, touch, haptics,
     IMU, sensors, scan, capture, LoRa, GNSS, NFC, power) has only a sim fake; GNSS/NFC/power have
     no interface yet. This is the documented Workstream C and is the bulk of bring-up (§2).
3. The security must-fix (§5) was done on 2026-11-24 except for the device TRNG and key storage.

So "will the software work on the hardware" = *the logic will; the board needs a memory decision and
is not fab-ready; and essentially none of the hardware-facing code is written yet.* The clean seam
structure is exactly what makes that remaining work drop-in rather than a rewrite.

## 1. Traceability — every firmware hardware need vs. what the board provides

Legend: ✅ board provides it · ⚠️ provided but unproven/placeholder · ❌ gap · 🔌 firmware seam is
**sim-only** (no real driver exists).

| Firmware need (seam) | Board provision (Rev B) | Status |
|---|---|---|
| Display `IDisplay` — 480×480 square QSPI AMOLED | QSPI pins + FPC; CO5300 controller on the panel (was 410×502; square per `docs/display-square-panel-selection.md`) | ⚠️🔌 FPC pinout generic, no driver, frame rate unmeasured |
| Touch `ITouch` (I²C) | CST9220 on the 480×480 panel; INT=IO40, RST=IO41 | ⚠️🔌 no driver (likely a port from the Waveshare example) |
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
| TRNG / secure boot / key storage | ESP32-S3 eFuse/DS/TRNG | ❌ no device TRNG or key storage yet; keys come from `crypto::IEntropy`, seeded ones exist only in `firmware/fixtures` |

## 2. The driver layer (Workstream C) — the bulk of bring-up

No ESP-IDF/Espressif/radio/sensor driver exists anywhere in-tree; the firmware is explicitly a
host-build skeleton (`firmware/README.md`). Each seam needs a real implementation on ESP-IDF v6.1:
display (CO5300 QSPI), touch (CST9220), haptics (DRV2605), `IMotionHub` (BHI260AP SPI), `ISensorSource`
(AFE4500 + TMP117 + ADS1220 over SPI/I²C), `IScanSource`/`ICaptureSource` (NimBLE + Wi-Fi promiscuous),
the LoRa MeshCore adapter (SX1262), plus **new** `IGnss`, `INfc`, `IPower` interfaces + drivers. The
payoff of simulator-first is that these drop in behind the existing seams without touching services —
but none is written, so today the firmware cannot read a sensor, light a pixel, or send a packet on
real hardware.

## 3. Resource fit — RESOLVED, with a pin consequence

The owner confirmed **ESP32-S3R8: 8 MB octal PSRAM, 16 MB flash** (2026-11-05), matching the
firmware's architecture target. The demand now fits:
- **Capture: 2 × 2 MiB = 4 MiB** (`CaptureService` owns a Wi-Fi and a BLE ring, `kDefaultMaxBytes =
  2 MiB` each) — comfortably within 8 MB.
- LVGL heap 256 KiB + a **450 KiB full framebuffer (480×480×2 = 460,800 B)** + detection/contact/
  conversation state (all 256-capped) — all fit in PSRAM. (The old "~412 KiB" was a unit slip: 410×502×2
  is 402 KiB; the square panel is ~12% more pixels.)
- 16 MB flash is comfortable for app + LVGL assets + dual-OTA + NVS + sealed-log/config partitions.

**Pin consequence of going octal:** the ESP32-S3's octal PSRAM/flash use **GPIO33–37** for the extra
SPI data lines. The Rev B netlist (built around the quad-PSRAM N4R2, which left those free)
deliberately put the **PDM mic on IO33/IO34** and the **sensor-flex AFE on IO36 (INT)/IO37 (CS)**.
Those four signals must move to free GPIOs and be re-routed, and the module changes from the MINI-1
to a **WROOM-1-N16R8-class** part (octal, larger land pattern) or a bare S3R8 + discrete octal PSRAM.
Plenty of free GPIOs exist; this is a pin-map + floorplan edit, not a feature loss.

SRAM (~512 KB internal) remains the real pressure point — LVGL heap and driver DMA buffers compete
there regardless of PSRAM size; only measurable once an ESP-IDF build exists.

## 4. Timing / real-time risks (only provable on silicon)

- **480×480 QSPI LVGL frame rate is unmeasured** — the single biggest unknown; the SDL sim hides all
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

Done 2026-11-24: `SecurityService` seals with real crypto to a provisioned owner key and refuses without
one; `SimSealer` is out of release builds; keys and nonces come from `crypto::IEntropy`; the release
sdkconfig builds a signed image. Still needed before real data: `esp_fill_random` behind `IEntropy`,
eFuse provisioning and encrypted NVS key storage, none of which has run on a chip.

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

## 8. Owner component spec (2026-11-05) — reconciliation vs. Rev B

The owner supplied an updated full component list. It resolves the memory question and fills the ALS
gap, but diverges from the Rev B netlist in several places. ✅ = agreed/adopt · 🟡 = minor swap ·
❓ = needs an owner decision (consequence noted).

| Item | Owner spec | Rev B board | Note |
|---|---|---|---|
| MCU / memory | ESP32-S3R8, 8 MB octal PSRAM, 16 MB flash | MINI-1-N4R2 (2/4) | ✅ adopt; forces IO33–37 repin + module change (§3) |
| Ambient light | ALS (auto-brightness) | **absent** | ✅ **add** — fills the gap §1 flagged |
| Mesh stack | "LoRa (Meshtastic)" | MeshCore (ADR 0001) | ✅ **RESOLVED 2026-11-05: MeshCore stands** (ADR 0001 unchanged). The spec's "Meshtastic" was shorthand for the LoRa mesh; the stack is MeshCore (MIT) + Reticulum-via-RNode. |
| Charge / data port | **USB-C** + optional Qi | sealed **pogo dock**, no port | ✅ **RESOLVED: keep the sealed pogo dock** (carries 5 V + USB D+/D−; no port penetration). Qi optional later. See `pcb-rev-c-bom.md`. |
| IMU | BMI270 / LSM6DS-class (no hub) | BHI260AP (smart hub) | ✅ **RESOLVED: BHI260AP smart hub** — MCU sleeps, feeds fall/gait. |
| PPG / biosensor | MAX30101-class (PPG only) | AFE4500 (PPG + ECG/EDA) | ✅ **RESOLVED: PPG-only (ADI MAX86141)** — rest/recovery focus; ECG/EDA dropped. Heat-flux ADS1220 now optional (see `pcb-rev-c-bom.md`). |
| microSD | removable slot | soldered SD-NAND | ✅ **RESOLVED: soldered SD-NAND** — sealed; captures sync via the companion. |
| PMU | AXP2101-class | nPM1300 (placeholder) | 🟡 swap to AXP2101 (well-supported, ESP ecosystem) |
| RTC | PCF8563 | PCF85063A | 🟡 part swap |
| Battery | ~500 mAh+ | 400 mAh | 🟡 uprate (LoRa TX + GPS draw) |
| GNSS | MAX-M10S (or L76K/ATGM336H) | MAX-M10S (stand-in for MIA-M10Q) | ✅ consistent; finalize part |
| Barometer / magnetometer | optional (BMP5 / 3-axis) | absent | 🟡 optional adds |
| Crown, buttons, haptics, NFC, display, LoRa SX1262 | encoder+push, 2 buttons, DRV2605L, NFC, QSPI AMOLED, SX1262 | same | ✅ aligned |

The five ❓ rows are owner decisions; each changes the BOM and (for the mesh and IMU rows) touches
firmware seams. The rest can be adopted into a Rev C BOM directly.
