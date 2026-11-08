# TOTEM Rev C BOM — owner-decided (2026-11-05)

The target bill of materials for the next board spin, consolidating the owner's component decisions
(see `docs/firmware-hardware-feasibility.md` §8 for the reconciliation they came from). This
supersedes the Rev B placeholders. It is a **decisions/spec document** — turning it into a
fabricable board means updating `hardware/gen/design_totem.py`, replacing the placeholder symbols,
filling the TBD RF values, and running ERC/DRC (see §Path).

## Confirmed decisions

| Domain | Rev C choice | vs. Rev B | Why / implication |
|---|---|---|---|
| **MCU + memory** | **ESP32-S3R8** — 8 MB octal PSRAM, 16 MB flash (WROOM-1-N16R8-class module, or bare S3R8 + octal PSRAM) | was MINI-1-N4R2 (2/4 MB) | matches the firmware's target; everything fits. **Octal PSRAM reclaims GPIO33–37**, so the PDM mic (was IO33/34) and the sensor-flex AFE control (was IO36/37) **move to free GPIOs and re-route** |
| **Mesh stack** | **MeshCore (MIT) + Reticulum via RNode** (ADR 0001) | same | **not Meshtastic** (GPL-3 + trademark); the spec's "Meshtastic" was shorthand |
| **Charge / data** | **Sealed pogo dock** — pins carry 5 V + USB D+/D−; optional Qi later; **no USB-C port** | same as Rev B | keeps the tonneau watertight; the dock does charging + USB-CDC + firmware flashing |
| **IMU** | **BHI260AP** smart hub (SPI) | same part, was a placeholder symbol | on-hub step/activity/fusion lets the MCU sleep; feeds fall/gait a ≥25 Hz stream. Replace the placeholder with the datasheet symbol/footprint |
| **PPG / biosensor** | **ADI MAX86141** optical AFE — **PPG only** (HR/HRV/SpO2) + green/IR LEDs + photodiode | Rev B had **AFE4500** (PPG + ECG + EDA) | rest/recovery-focused → **drop ECG + EDA**; simpler flex, fewer electrodes. Firmware `ISensorSource` ECG/EDA fields simply go unused (it is a superset — no code change) |
| **Skin / ambient temp** | 2× **TMP117** (skin @0x48, ambient @0x49) | same | unchanged |
| **Ambient light** | **ADD an ALS** (I²C, VEML7700-class) for auto-brightness | **absent in Rev B** | fills the gap the feasibility pass flagged; new part (main board or flex) |
| **PMU** | **AXP2101** (I²C) | was nPM1300 placeholder | mature ESP-ecosystem PMU; set the 3V3 / 1V8 rails |
| **RTC** | **PCF8563** | was PCF85063A | owner spec; both I²C, 32.768 kHz |
| **Battery** | **~500 mAh+** Li-Po (curved tonneau cell) | was 400 mAh | headroom for LoRa TX + GPS draw |
| **GNSS** | u-blox **MIA-M10Q** (watch-size) | finalize from the MAX-M10S stand-in | I²C to host + UART test pads |
| **Storage** | **Soldered SD-NAND** (4–8 GB, SPI) | same | sealed; captures/logs sync off via the companion (Web Serial/BLE) |
| **LoRa** | **SX1262** + TCXO + BGS12 RF switch | same | fill TBD PA/LNA/antenna match from Semtech ref |
| **NFC** | **ST25R3916** | finalize from the ST25R3911B stand-in | tap-to-trust reader / card-emulation |
| **Display + touch** | **2.16" 480×480 square QSPI AMOLED (CO5300) + CST9220 I²C touch** | **was 410×502 rectangular** | case pivoted tonneau→**square** (tooling over budget); square avoids the round-panel corner waste. FPC pinout `[unknown]` for the bare 2.16" panel — confirm from the vendor drawing. See `docs/display-square-panel-selection.md` |
| **Crown / buttons / haptics / mic** | virtual crown (3 buttons), DRV2605L LRA, PDM mic | same, **but the mic repins off IO33/34** (octal PSRAM) | — |
| **Optional (owner-flagged)** | barometer (BMP5-class), magnetometer (3-axis) | not in Rev B | add if board area allows |

## Dropped vs. Rev B — one sub-item to confirm

Switching PPG to the **PPG-only MAX86141** removes the AFE4500's **ECG front-end and EDA electrodes**
from the sensor flex. The Rev B flex also carried an **ADS1220 + heat-flux thermopile** for a
core-temp estimate. For a rest/recovery device the **skin TMP117 alone** feeds the firmware's ECTemp
model fine, so the **ADS1220 heat-flux path becomes optional** — recommend **dropping it** to simplify
the flex unless heat-flux core-temp is specifically wanted. *(Open: keep or drop ADS1220 heat-flux.)*

## Firmware implications

- **Mesh / port / storage:** none — MeshCore was already the plan; the pogo dock's USB and the
  companion's pcap export are already how flashing and capture-exfil work.
- **IMU:** the `IMotionHub` seam already matches a BHI260AP; still needs the real ESP-IDF driver and
  the deferred FallGait→hub-events migration.
- **PPG-only:** `ISensorSource`'s ECG/EDA/heat-flux fields go unused (superset; no code change).
- **ALS (new):** needs a small seam — either an `IAmbientLight` interface or an ALS field on
  `ISensorSource` — plus a brightness mapping. Minor, additive.

## Path to a fabricable Rev C board

1. **Update `hardware/gen/design_totem.py`:** module → S3R8/WROOM-N16R8; repin mic + AFE off IO33–37;
   AFE4500 → MAX86141 (+ LED/PD optical front-end); add ALS; nPM1300 → AXP2101; PCF85063A → PCF8563;
   uprate battery; finalize MIA-M10Q + ST25R3916; drop ADS1220 heat-flux (pending the open item);
   optional baro/mag; **change the board outline from the tonneau to a square** sized to the 2.16"
   480×480 panel (outline `[MEASURE]` — pending the vendor 2D drawing + caliper). *(Needs KiCad; not
   doable in a KiCad-less environment — flagged for the Track-A machine.)*
2. **Replace the placeholder symbols/footprints** (BHI260AP, AXP2101, MAX86141) with datasheet parts.
3. **Fill the TBD RF** (LoRa/GNSS/NFC match networks, PMU rail-set resistors) from vendor reference designs.
4. **Regenerate KiCad** (`python hardware/gen/build.py`); open in KiCad 8+ and **run ERC + DRC**.

Then the software-on-hardware half (`docs/firmware-hardware-feasibility.md` §7): write the ESP-IDF HAL
drivers behind each seam, bring up on a T-Watch Ultra first, measure the 410×502 QSPI frame rate, and
wire `RealSealer` + a TRNG identity.
