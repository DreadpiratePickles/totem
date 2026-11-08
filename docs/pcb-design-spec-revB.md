# TOTEM — PCB Design Specification, Rev B (tonneau main board + caseback sensor flex)

> **Superseded in part (2026-11-08):** the display and case/outline in this Rev B spec are superseded by the square pivot (2.16" 480×480 square AMOLED, square case); see `docs/display-square-panel-selection.md` and `docs/pcb-rev-c-bom.md`. The rest is kept as Rev B history.

*Supersedes Rev A (`pcb-design-spec.md`, round 34 mm board). Generated KiCad projects live in
`hardware/main-board/` and `hardware/sensor-flex/`; regenerate with `python hardware/gen/build.py`.
The design intent is the code in `hardware/gen/design_totem.py`; this document is the narrative.*

> **BOM reconciliation:** the Phase-1 dev board (T-Watch Ultra) and the ranked **Rev-C** part-upgrade
> candidates (IMU BHI360/385, PPG MAX86178, GNSS u-blox F11, PMU nPM1300, …) are tracked in
> `docs/hardware-bom-reconciliation.md`. The Rev-C selections are pending the owner's priorities.

## 0. What is verified and what is not

| | status |
|---|---|
| Pin tables of ESP32-S3-MINI-1, SX1262, BGS12WN6 RF switch, MAX-M10S, ST25R3911B, PCF85063A, DRV2605L, SPH0641 mic, TMP117, ADS1220, USBLC6-2 | **verified**: taken from KiCad 7's symbol libraries |
| Every net in both schematics | **verified**: `kicad-cli` netlist exported and compared pin-by-pin to the design intent; zero mismatches, zero geometric collisions |
| BHI260AP, nPM1300, AFE4500 | **PLACEHOLDERS**: functional pin names with 1..n numbering, courtyard-only footprints. Vendor sites were unreachable from the build environment. Replace from datasheets before layout. |
| External RF/crystal values (`TBD`) | from the Semtech, ST and antenna vendors' reference designs, then bench-tuned on-wrist |
| ERC / DRC | not run: KiCad 7's CLI has neither. Run in KiCad 8+ (or 10 with Konnect) on the Mac |

Stand-ins chosen for library coverage, each a same-family part with the same external circuit:
MAX-M10S for MIA-M10Q (10.1 × 9.7 mm vs 4.5 × 4.5), ST25R3911B for ST25R3916 (same QFN32 family),
PCF85063A for RV-3028-C7, TMP117 for MAX30208. Swap at Rev C once the exact symbols exist.

## 1. Architecture

Two boards:

* **Main board**: 44 × 32 mm rounded rectangle, 6 layers, both sides populated. Compute, radios, power, storage, haptics, display and sensor-flex connectors.
* **Sensor flex**: caseback, 2-layer polyimide, ~30 × 24 mm. PPG optics and AFE, EDA electrodes, two temperature sensors, heat-flux sensor and its 24-bit ADC. Connects to the main board through a Hirose BM24-40 (0.35 mm, 40 pins).

```
 battery ─ PMIC(nPM1300*) ─┬─ 3V3  ─ ESP32-S3 · SX1262 · MAX-M10S · ST25R39xx · RTC · DRV2605 · SD-NAND · mic · IMU VDDIO
                           ├─ 1V8  ─ AMOLED logic · IMU core
                           ├─ 3V3A ─ (ferrite) AFE4500* · TMP117 ×2 · ADS1220
   VBAT ─(ferrite)─ VLED ──┴─────── PPG LEDs
 * placeholder
```

## 2. Power tree

| rail | source | feeds | notes |
|---|---|---|---|
| VBUS | pogo dock 5 V through USBLC6-2 ESD | PMIC charger input | PWR_FLAG |
| VBAT | 1S Li-Po 400 mAh (352545) with PCM, JST SH | PMIC, VLED | NTC on `BAT_NTC` (10 k fixed if the cell has none) |
| VSYS | PMIC system node | internal | |
| 3V3 | PMIC buck 1 (2.2 µH) | everything digital | ≥10 µF at the ESP32 module |
| 1V8 | PMIC buck 2 (2.2 µH) | display logic, IMU VDD | |
| 3V3A | 3V3 through ferrite + 10 µF/100 nF | sensor flex analog | one solid ground; separate by placement, not by ground splits |
| VLED | VBAT through ferrite + 22 µF | PPG LED anodes (via AFE TX pins) | pulsed current stays off the 3V3 rail |

Ship mode / power button: `SHPHLD` pusher (SW3). PMIC interrupt to `IO35`. I²C on the shared bus.

## 3. Buses and the ESP32-S3-MINI-1 pin map (as generated)

| bus | members | pins |
|---|---|---|
| I²C0 | PMIC, RTC, DRV2605L, MAX-M10S, touch controller (via display FPC), TMP117 ×2 (via flex) | SDA IO8, SCL IO9, 4k7 pull-ups |
| SPI (shared) | SX1262, SD-NAND, ST25R39xx, BHI260AP, AFE4500 and ADS1220 (via flex) | SCK IO12, MOSI IO11, MISO IO13 |
| QSPI display | AMOLED | CLK IO4, CS IO5, D0 IO6, D1 IO7, D2 IO18, D3 IO2, RST IO47 (TE not used) |
| PDM | SPH0641 mic | CLK IO33, DATA IO34 |
| USB | pogo dock | D- IO19, D+ IO20 |
| UART0 | debug test pads | TXD0 / RXD0 |

| GPIO | signal | GPIO | signal |
|---|---|---|---|
| IO0 | BOOT / menu button | IO21 | NFC_CS |
| IO1 | select button | IO35 | PMIC_INT |
| IO3 | RTC_INT | IO36 | AFE_INT |
| IO10 | LORA_NSS | IO37 | AFE_CS |
| IO14 | LORA_DIO1 | IO38 | IMU_CS |
| IO15 | LORA_BUSY | IO39 | IMU_INT |
| IO16 | LORA_NRST | IO40 | TOUCH_INT |
| IO17 | SD_CS | IO41 | TOUCH_RST |
| IO42 | NFC_IRQ | IO46 | ADS_DRDY (input; strapping pin, harmless high) |
| IO48 | ADS_CS | IO45, IO26 | left open (strapping / PSRAM CS) |

The module must be the **quad-PSRAM `-N4R2`** variant so IO33–IO37 are free. IO45 is never driven.

## 4. Radios

* **2.4 GHz**: inside the module; antenna end on a board edge with the datasheet keep-out.
* **LoRa**: SX1262 in DC-DC mode, 32 MHz TCXO on XTA powered from DIO3, DIO2 drives a BGS12WN6 SPDT (TX path RFO→match→RF1, RX path RFI_P/N→match→RF2), RFC→3-element pi→chip antenna at the 6 o'clock edge. All match values `TBD` from Semtech's reference; tune on-wrist with a VNA.
* **GNSS**: MAX-M10S (integrated LNA/SAW) on I²C, UART to test pads, series match to a chip antenna at the 12 o'clock edge.
* **NFC**: ST25R39xx on SPI with IRQ, 27.12 MHz crystal, EMC filter + matching + differential loop antenna on flex under the bezel, receiver taps to RFI1/RFI2. Card emulation and tag reading only; no payments.

## 5. Sensor flex

| part | role | interface |
|---|---|---|
| AFE4500 (placeholder) | 4-LED / 2-PD PPG + EDA electrode pair | SPI (CS IO37, INT IO36), RESETZ pulled up |
| D1–D4 | green ×2, red, IR emitters | anodes VLED, cathodes AFE TX1–TX4 |
| PD1, PD2 | photodiodes | AFE PDn_INP/INM |
| E1, E2 | Ti / 316L electrodes on the caseback | series R `TBD` to AFE electrode inputs |
| TMP117 ×2 | skin (0x48) and ambient (0x49) | I²C0 |
| HF1 gSKIN XM + ADS1220 | heat flux, µV level, PGA 128 | SPI (CS IO48, DRDY IO46), 1 k / 100 n input filter |

Connector J2 (main) / J1 (flex), BM24-40: 1–2 GND, 3–4 3V3A, 5–6 1V8, 7–8 VLED, 9–10 GND, 11 SCK, 12 MOSI, 13 MISO, 14 AFE_CS, 15 AFE_INT, 17 ADS_CS, 18 ADS_DRDY, 19 SDA, 20 SCL, 22 GND, others GND.

## 6. Display

24-pin 0.5 mm FPC (FH12-24S) with a generic assignment: GND, 1V8, 3V3, QSPI CS/CLK/D0–D3, RST, (TE unused), touch SDA/SCL/INT/RST, GND. **Re-pin to the chosen panel's FPC** (CO5300/SH8601-class QSPI AMOLED with CST9217 touch) before layout.

## 7. Stackup and rules (main board)

6 layers, 0.8 mm: L1 signal/RF, L2 solid GND, L3 signal, L4 power, L5 GND, L6 signal (skin-side components). 50 Ω microstrip on L1 over L2 for the two RF feeds; the fab sets widths. 0.1 mm trace/space, 0.2/0.45 mm vias, ENIG. Two-sided reflow.

## 8. Floorplan (board frame: x along 12→6 o'clock, y along 9→3 o'clock)

Top: ESP32 module centre-right with its antenna end at the 3 o'clock edge; MAX-M10S and its antenna at 12 o'clock (x = -20); mic at the 9 o'clock edge; display FPC connector along the 9 o'clock edge; pushers at the 3 o'clock edge (menu, power, select).
Bottom: SX1262 + TCXO + switch + match at 6 o'clock beside the LoRa antenna (x = +18); ST25R39xx and crystal centre-left; PMIC and inductors near the battery connector; SD-NAND, RTC, DRV2605 fill the remaining corners; BM24 plug to the flex at centre; pogo/test pads along one edge.

## 9. Build order

1. `python hardware/gen/build.py` → projects, netlists, PDFs, BOMs (this repo).
2. On the Mac (KiCad 8+ or 10 + Konnect): open `hardware/main-board/totem-main.kicad_pro`, run ERC; replace the three placeholders with datasheet symbols; fill `TBD` values from reference designs.
3. `hardware/gen/boardgen.py` seeds the board with the outline, stackup and placement; route in the GUI (power → RF → QSPI → the rest); DRC.
4. Fab 6-layer + 2-layer flex, stencil, assemble; bring-up order per Rev A §10.

## 10. Open risks

Placeholders (3 ICs), antenna performance in a tonneau, AFE4500 EDA pin arrangement, PSRAM variant availability, panel FPC pinout, link budget of the shared SPI bus (LoRa + NFC + IMU + AFE + ADC on one bus is fine at these rates but check the AFE sample timing against LoRa TX bursts), regulatory for the bare SX1262 and NFC reader.
