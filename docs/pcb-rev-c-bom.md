# TOTEM Rev C BOM — owner-decided (2026-11-05)

The target bill of materials for the next board spin, consolidating the owner's component decisions
(see `docs/firmware-hardware-feasibility.md` §8 for the reconciliation they came from). This
supersedes the Rev B placeholders. It is a **decisions/spec document** — turning it into a
fabricable board means updating `hardware/gen/design_totem.py`, replacing the placeholder symbols,
filling the TBD RF values, and running ERC/DRC (see §Path).

## Confirmed decisions

| Domain | Rev C choice | vs. Rev B | Why / implication |
|---|---|---|---|
| **MCU + memory** | **Bare ESP32-S3R8** (QFN-56, 7×7×0.85 mm, 8 MB octal PSRAM in package) + **W25Q128JVP** 16 MB quad flash + 2.4 GHz chip antenna | was a WROOM-1-N16R8 module (18×25.5×3.1 mm), before that MINI-1 | The module set the thickness. The bare chip saves about 2.2 mm and most of the module's area. The radio match is a starting network and is not modular-certified. GPIO33–37 stay open for the in-package PSRAM. |
| **Mesh stack** | **MeshCore (MIT) + Reticulum via RNode** (ADR 0001) | same | **not Meshtastic** (GPL-3 + trademark); the spec's "Meshtastic" was shorthand |
| **Charge / data** | **Sealed pogo dock** — pins carry 5 V + USB D+/D−; optional Qi later; **no USB-C port** | same as Rev B | keeps the tonneau watertight; the dock does charging + USB-CDC + firmware flashing |
| **IMU** | **BHI260AP** smart hub (SPI) | same part, was a placeholder symbol | on-hub step/activity/fusion lets the MCU sleep; feeds fall/gait a ≥25 Hz stream. Replace the placeholder with the datasheet symbol/footprint |
| **PPG / biosensor** | **ADI MAX86141** optical AFE — **PPG only** (HR/HRV/SpO2) + green/IR LEDs + photodiode | Rev B had **AFE4500** (PPG + ECG + EDA) | rest/recovery-focused → **drop ECG + EDA**; simpler flex, fewer electrodes. Firmware `ISensorSource` ECG/EDA fields simply go unused (it is a superset — no code change) |
| **Skin / ambient temp** | 2× **TMP117** (skin @0x48, ambient @0x49) | same | unchanged |
| **Ambient light** | **ADD an ALS** (I²C, VEML7700-class) for auto-brightness | **absent in Rev B** | fills the gap the feasibility pass flagged; new part (main board or flex) |
| **PMU** | **AXP2101** (I²C) | was nPM1300 placeholder | mature ESP-ecosystem PMU; set the 3V3 / 1V8 rails |
| **RTC** | **PCF8563** | was PCF85063A | owner spec; both I²C, 32.768 kHz |
| **Battery** | **~300 mAh** flat pouch, about 30×24×3.0 mm, in a bottom pocket | was a curved tonneau cell, and the README's 1000 mAh figure | A 1000 mAh cell does not fit a stack aimed at about 9.5 mm. Run `tools/watch_budget.py`. |
| **GNSS** | u-blox **MIA-M10Q** (watch-size) | finalize from the MAX-M10S stand-in | I²C to host + UART test pads |
| **Storage** | **Soldered SD-NAND** (4–8 GB, SPI) | same | sealed; captures/logs sync off via the companion (Web Serial/BLE) |
| **LoRa** | **SX1262** + TCXO + BGS12 RF switch | same | fill TBD PA/LNA/antenna match from Semtech ref |
| **NFC** | **ST25R3916** | finalize from the ST25R3911B stand-in | tap-to-trust reader / card-emulation |
| **Display + touch** | **2.16" 480×480 square QSPI AMOLED (CO5300) + CST9220 I²C touch** | **was 410×502 rectangular** | case pivoted tonneau→**square** (tooling over budget); square avoids the round-panel corner waste. FPC pinout `[unknown]` for the bare 2.16" panel — confirm from the vendor drawing. See `docs/display-square-panel-selection.md` |
| **Crown / buttons / haptics / mic** | virtual crown (3 buttons), DRV2605L LRA, PDM mic | same, **but the mic repins off IO33/34** (octal PSRAM) | — |
| **Optional (owner-flagged)** | barometer (BMP5-class), magnetometer (3-axis) | not in Rev B | add if board area allows |

## Electrical corrections (2026-11-14)

- **MAX86141** VDD_ANA and VDD_DIG are 1.7–2.0 V (absolute maximum 2.2 V). They are on the 1.8 V rail. The old 3.3 V connection was over the absolute maximum. SCLK, SDI and CSB accept 3.3 V (VIH 1.4 V, pin absolute maximum 6 V). SDO only swings to 1.8 V, so a 74LVC1T45 translates it onto its own GPIO. INT is open-drain and shares that GPIO's wire-OR after a 3.3 V pull-up. VLED is specified from 3.1 V, so PPG should stop when the cell is below that.
- **GPIO3, GPIO45, GPIO46** have pull-downs and no other load. GPIO45 high would select a 1.8 V flash rail. GPIO46 high with GPIO0 low is an invalid boot combination. The RTC, PMIC and PPG interrupts share GPIO42.
- **NFC IRQ** is a test point. The ST25 is polled. Its IRQ pin is push-pull and cannot join the open-drain wire-OR.
- **BHI260AP, AXP2101 and the ALS** still use functional pin numbers on a body-sized footprint. Redraw those three from the datasheets before fabrication. The MAX86141 footprint uses the datasheet ball names; confirm the A1 corner on the mechanical drawing.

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
