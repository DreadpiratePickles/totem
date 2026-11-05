# WRAITH Watch — PCB Design Specification (Rev A)

> **Dev-board vs this design:** this Rev-A custom board uses discrete sensors (BMI270, MAX86141, …).
> The **Phase-1 dev board (T-Watch Ultra)** differs — see `docs/hardware-bom-reconciliation.md` for
> its real BOM (BHI260AP, MIA-M10Q, 1100 mAh, no onboard biosensors) and the ranked Rev-C
> part-upgrade candidates pending owner decision.

This is the **engineering design** for the custom board: the electrical design,
RF and power architecture, layer stackup, floorplan, production BOM, and fab
rules. It is complete enough to capture as a schematic and route in KiCad.

**What is designed here vs. what still needs a tool or bench.** Everything below
is design intent at the schematic/architecture level. The following are explicitly
**not** proven in this document and must be done in the layout tool and on the
bench: exact RF matching-network values (copy the chip and antenna vendor
reference designs, then tune with a VNA on-wrist), controlled-impedance trace
widths (the fab's stackup calculator sets these), final GPIO assignment against
the exact module strapping pins, and a DRC/ERC-clean board. Treat every part
number and pin as **to-verify against the current datasheet** before committing.

Target: a round, 4-layer, ~34 mm wrist board with **no external antenna** (2.4 GHz
in-module, sub-GHz on an integrated chip antenna), carrying the converged design:
ESP32-S3 + LoRa, a round AMOLED, the wellness sensor suite, microSD, and a
wearable PMIC.

---

## 1. System block diagram

```mermaid
graph TD
  BAT["LiPo 1S 3.7V ~500mAh"] --> PMIC["BQ25120A PMIC\ncharger + buck + LDO"]
  DOCK["Pogo dock\n5V + USB D+/D- + EN/BOOT"] --> ESD["USBLC6-2 ESD"] --> PMIC
  ESD --> MCU
  PMIC -->|3V3 buck| V33["3V3 digital rail"]
  PMIC -->|LDO 3V3A| V33A["3V3 analog rail"]
  BAT --> FG["MAX17048 fuel gauge"]
  BAT -->|VLED filtered| PPG

  V33 --> MCU["ESP32-S3-MINI-1\n(2.4GHz WiFi/BLE, in-module antenna)"]
  V33 --> LORA["SX1262 + 32MHz TCXO"]
  LORA --> RFMATCH["Match + pi-net"] --> ANT["Sub-GHz chip antenna\n(edge, GND keep-out)"]
  V33 --> DISP["Round AMOLED\nQSPI + cap touch"]
  V33 --> SD["microSD"]

  MCU -->|SPI3| LORA
  MCU -->|SPI3| SD
  MCU -->|QSPI/SPI2| DISP
  MCU -->|I2C0| BUS

  subgraph BUS["I2C0 sensor bus (400 kHz)"]
    IMU["BMI270 accel+gyro"]
    PPG["MAX86141 PPG HR/SpO2"]
    TMP["MAX30208 skin temp"]
    BARO["BMP390 altimeter"]
    ALS["VEML7700 light"]
    HAP["DRV2605L + LRA"]
    RTC["PCF8523 RTC"]
    FG
    TOUCH["CST816 touch"]
  end

  MCU -. optional .-> GNSS["GNSS module + chip ant (DNP)"]
```

---

## 2. Power tree

Single 1S LiPo, 3.0–4.2 V. One wearable PMIC does charging and regulation so the
board stays tiny.

| Rail | Source | Voltage | Feeds | Notes |
|---|---|---|---|---|
| VBAT | LiPo cell | 3.0–4.2 V | PMIC in, fuel gauge, PPG VLED (filtered) | Cell must have its own protection PCM. |
| 3V3 (digital) | BQ25120A buck | 3.3 V, up to ~1.3 A | ESP32-S3, SX1262, display logic, microSD, digital sensors | Main rail. Sized for WiFi/LoRa TX current pulses. |
| 3V3A (analog) | BQ25120A LDO | 3.3 V, ~100 mA | MAX86141 AVDD, MAX30208, analog refs | Separate LDO branch to keep optical readings quiet. |
| VLED | VBAT via ferrite + bulk cap | ~3.0–4.2 V | MAX86141 LED driver | Pulsed high current; big local reservoir cap, not off the 3V3 rail. |

Design rules for power:
- **One solid ground plane (L2), unbroken.** Do not split analog/digital grounds on
  a board this small. Separate by placement instead: analog sensors in a quiet
  corner, the buck switcher and RF away from them.
- Decouple every IC with a 100 nF close to each supply pin plus a 1–10 µF bulk per
  rail. Follow each chip's datasheet decoupling exactly (SX1262 and the MINI-1 have
  specific networks).
- Keep the BQ25120A buck inductor loop tiny and away from the PPG analog section
  and the RF antenna corner.
- The ESP32-S3 draws ~0.5 A bursts on 2.4 GHz TX. Place a ≥10 µF bulk cap right at
  the module's 3V3 pins.

Charging and programming use a **pogo dock**, not an onboard USB-C connector, to
save space: dock pads carry 5 V, USB D+, USB D-, EN, BOOT (GPIO0), and GND. USB
goes to the ESP32-S3 native USB pins through a USBLC6-2 ESD array. If you would
rather have USB-C on the board for convenience, add a USB-C sink (two 5.1 kΩ CC
resistors) and the same ESD part; it costs about 3×3 mm of edge.

---

## 3. Bus allocation

| Bus | Peripheral | Select / control lines |
|---|---|---|
| **I2C0** (400 kHz, 4.7 kΩ pull-ups) | BMI270, MAX86141 (I2C mode), MAX30208, BMP390, VEML7700, DRV2605L, PCF8523, MAX17048, CST816 touch | Shared SDA/SCL; addresses below |
| **SPI3** (shared) | SX1262 LoRa, microSD | Separate chip-selects; not driven simultaneously at high throughput |
| **SPI2 / QSPI** | Round AMOLED display | 4 data + clk + cs + reset + TE |
| In-module | SPI flash (+PSRAM if variant has it) | Not exposed |
| USB (native) | Pogo dock / USB-C | GPIO19 D-, GPIO20 D+ |

**I2C address map** (resolve the one collision):

| Device | Address | Note |
|---|---|---|
| BMI270 | **0x69** | Default is 0x68; strap SDO high to move it off the RTC. |
| PCF8523 RTC | 0x68 | Fixed. Reason BMI270 is moved. |
| MAX86141 | 0x5E | PPG AFE |
| MAX30208 | 0x50 | Addr pins set exact value |
| BMP390 | 0x77 | |
| VEML7700 | 0x10 | |
| DRV2605L | 0x5A | |
| MAX17048 | 0x36 | |
| CST816 touch | 0x15 | |

---

## 4. Proposed ESP32-S3 pin map

Proposed allocation for the **ESP32-S3-MINI-1**. Validate against the exact module
datasheet and respect the strapping pins (GPIO0 boot, GPIO3, GPIO45 VDD_SPI,
GPIO46) and the native-USB pins (GPIO19/20). Do not hang boot-critical loads on
strapping pins.

| Function | Signal | GPIO |
|---|---|---|
| I2C0 | SDA / SCL | 8 / 9 |
| SPI3 | SCK / MOSI / MISO | 12 / 11 / 13 |
| LoRa | NSS / DIO1 / BUSY / NRST | 10 / 14 / 15 / 16 |
| microSD | CS | 17 |
| Display QSPI | CS / CLK / D0 / D1 / D2 / D3 | 5 / 4 / 6 / 7 / 21 / 18 |
| Display | RST / TE | 47 / 48 |
| Touch | INT / RST | 40 / 41 |
| Buttons | BTN1 / BTN2 | 1 / 2 |
| Crown encoder (optional) | A / B | 42 / 43 |
| IMU | INT1 (motion/wake) | 44 |
| PPG | INT | 38 |
| PMIC | INT | 39 |
| RTC | INT (alarm) | 36 |
| Haptics | DRV2605 trigger/EN | 35 |
| USB | D- / D+ | 19 / 20 |
| Boot/reset | BOOT / EN | 0 / CHIP_EN |

Pin pressure note: GPIO33–37 are free only on a module **without octal PSRAM**. If
you need PSRAM for the on-device ML, pick a **quad-PSRAM** variant (uses the flash
bus, keeps 33–37 free) rather than octal. See BOM note on the module.

---

## 5. RF design

### 5.1 2.4 GHz (WiFi / BLE)
Handled **inside the ESP32-S3-MINI-1** module, which has its own shielded PCB
antenna. Your board's only job: give the module's antenna end a clean edge.
- Place the module so its antenna end sits at the **board perimeter**.
- **No copper on any layer** under the module's antenna keep-out (follow the module
  datasheet keep-out dimensions exactly).
- Keep the battery, the display FPC, and metal shields away from that end.

### 5.2 Sub-GHz LoRa (SX1262, 915 MHz)
- Clock the SX1262 from a **32 MHz TCXO** powered by DIO3, for frequency stability
  across temperature. Specify the TCXO_XTAL config in firmware.
- RF chain: SX1262 RFIO → **Semtech reference matching network** for the SX1262
  (copy the values from the Semtech SX1262 reference design for your PA config) →
  **antenna matching pi-network** (3 components, place all three) → antenna.
- Antenna: an **integrated sub-GHz chip antenna** at a board-edge corner, e.g. an
  Ignion/Fractus miniature antenna or a Johanson 915 MHz chip antenna. Use the
  **antenna vendor's reference footprint, ground keep-out, and matching network
  exactly**. This is the single hardest part to miniaturize; expect reduced range
  versus a whip.
- Feed line: short, 50 Ω controlled-impedance microstrip on L1 over the L2 ground,
  with ground-via stitching along both sides.
- **Tune on-wrist with a NanoVNA.** The body detunes sub-GHz badly; tune the
  pi-network for best return loss in band while the watch is worn, not on the bench.

### 5.3 GNSS (optional, Do-Not-Populate)
Lay down footprints for a GNSS module (e.g. u-blox MAX-M10S) plus a GPS chip
antenna and an LNA, but leave unpopulated on Rev A. Add only if route tracking
justifies the antenna and power cost.

---

## 6. Layer stackup

4-layer, 0.8 mm finished, 1 oz copper, ENIG finish (flat pads for the fine-pitch
QFN and the module).

| Layer | Use |
|---|---|
| L1 (top) | Components + signal; RF feed line; ground fill |
| L2 | **Solid ground plane** (RF and high-speed reference). Unbroken. |
| L3 | Power distribution + slow routing |
| L4 (bottom / skin side) | Skin-facing optics + signal; ground fill |

- Ask the fab for a **controlled-impedance stackup**: 50 Ω single-ended microstrip
  on L1 referenced to L2. The fab sets the exact trace width from their dielectric
  heights; do not guess it.
- Keep the L1–L2 dielectric thin so the 50 Ω trace width stays sane and the ground
  reference is tight under RF and the QSPI display lines.
- Stitch ground vias generously: a via fence around the RF section and along the
  RF feed, and vias tying L1/L4 fills to L2.

---

## 7. Floorplan (round, ~34 mm)

Two component sides. Top side carries compute, radio, and power. Bottom side is
the skin side and carries the optical and contact sensors. The display mounts
above the top side on an FPC; the battery sits below the board or in the strap.

```text
TOP SIDE (facing display, away from skin)
            ┌───────── sub-GHz antenna corner ─────────┐
            │  (no copper keep-out, GND fence, pi-net)  │
   ┌────────┴───────────────────────────────────────────┴────────┐
   │  SX1262 + TCXO + match      ESP32-S3-MINI-1 (antenna end →    │
   │                              points to its own edge keep-out) │
   │                                                               │
   │  BQ25120A PMIC + buck L     microSD socket (edge)             │
   │  (switcher loop tight)                                        │
   │           MAX17048    DRV2605L   PCF8523    buttons/crown     │
   │                       display FPC ZIF connector               │
   └───────────────────────────────────────────────────────────────┘
            pogo-dock pads (charge + program) at bottom edge

BOTTOM SIDE (skin side)
   ┌───────────────────────────────────────────────────────────────┐
   │   optical window region (center-ish, under caseback glass):     │
   │        MAX86141 PPG  +  LEDs  |  photodiode                      │
   │        (opaque wall between LEDs and PD; keep clear window)      │
   │   MAX30208 skin temp (near a thermal pad to the caseback)       │
   │   BMI270   BMP390 (port vent)   VEML7700 (needs a light port)    │
   │   optional ECG electrode pad (ring) + finger-tap electrode      │
   └───────────────────────────────────────────────────────────────┘
```

Placement rules:
- **RF corner** isolated: SX1262, TCXO, match, and the chip antenna together at one
  edge, ground-fenced, far from the buck switcher and the PPG analog section.
- **Module antenna end** at a different edge with its own keep-out.
- **PPG optics** on the skin side with a clear optical window, opaque barrier
  between the LEDs and the photodiode, and the caseback pressing on skin.
- **BMP390** needs a pressure vent to outside air; **VEML7700** needs a light port.
- **MAX30208** wants a short thermal path to the metal caseback for a true skin
  reading.
- Keep the **crystal/TCXO and the switcher** away from analog and RF.

---

## 8. Production BOM (bare components)

Approximate single-unit prices; assembly-house (JLCPCB/PCBA) prices are lower.
Verify every part number and package against the current datasheet and stock.

| Ref | Part | Package | Function | ~$ |
|---|---|---|---|---|
| U1 | ESP32-S3-MINI-1-N8 | module, castellated | MCU, 2.4 GHz WiFi/BLE + antenna | ~3.00 |
| U2 | Semtech SX1262 | QFN-24 4×4 | LoRa sub-GHz transceiver | ~5.00 |
| Y1 | 32 MHz TCXO | 2.0×1.6 | SX1262 reference clock | ~1.00 |
| U3 | TI BQ25120A | WCSP/QFN | PMIC: charger + buck + LDO | ~2.00 |
| U4 | MAX17048 | µDFN | Battery fuel gauge | ~1.50 |
| U5 | ADI MAX86141 | OLGA 20 | PPG HR/SpO2 AFE | ~4.00 |
| U6 | ADI MAX30208 | WLP | Skin temperature ±0.1 °C | ~1.50 |
| U7 | Bosch BMI270 | LGA-14 2.5×3 | Accel + gyro | ~3.50 |
| U8 | Bosch BMP390 | LGA-10 2×2 | Barometric altimeter | ~1.50 |
| U9 | Vishay VEML7700 | 6.8×2.35 | Ambient light | ~1.00 |
| U10 | TI DRV2605L | VSSOP-10 | Haptic driver | ~1.50 |
| U11 | NXP PCF8523 | SO/HVSON | RTC | ~1.00 |
| U12 | USBLC6-2 | SOT-23-6 | USB/pogo ESD | ~0.30 |
| M1 | LRA (linear resonant actuator) | coin | Haptic feedback | ~2.00 |
| DS1 | Round AMOLED, QSPI + cap touch, ~1.2–1.3" | FPC module | Display | ~12.00 |
| J1 | microSD socket, push-push | SMD | Storage | ~0.80 |
| J2 | Display FPC ZIF connector | SMD | Display interface | ~0.50 |
| A1 | Sub-GHz chip antenna, 915 MHz | SMD | LoRa antenna | ~1.00 |
| BT1 | LiPo 1S ~500 mAh with PCM | cell | Power | ~6.00 |
| L1 | Buck inductor (per BQ25120A ref) | 2.0×1.6 | PMIC buck | ~0.20 |
| — | Passives: 0402 R/C, matching caps/inductors (0402/0201), ferrites | — | Decoupling, matching, pull-ups | ~3.00 |
| — | Tactile buttons ×2, optional rotary encoder | SMD | Input | ~1.50 |

Rough board BOM: **about $55–70 in parts at qty 1**, less in volume. Add the bare
4-layer PCB and assembly.

**Module / PSRAM note.** The `-N8` variant has 8 MB flash and **no PSRAM** but frees
GPIO33–37. If the on-device ML needs PSRAM, use a **quad-PSRAM** variant (keeps
those GPIOs free) rather than octal, and confirm the exact MINI-1 PSRAM part number
and stock at design time; if none is available small enough, the WROOM-1-N8R2 is
the fallback at a modest size increase.

---

## 9. Fab and assembly rules

- **Stackup:** 4-layer, 0.8 mm, 1 oz copper, ENIG. Request a controlled-impedance
  build (50 Ω microstrip on L1 / L2).
- **Design rules:** 0.1 mm min trace/space (use 0.127 mm where you can), 0.2 mm via
  drill / 0.45 mm pad as the default, 0.15 mm / 0.35 mm only where density forces
  it. Confirm these against your chosen fab's capability sheet.
- **Fine-pitch parts:** SX1262 (0.5 mm QFN), MAX86141 (OLGA), BQ25120A (WCSP if you
  pick that package) need good paste/stencil and ENIG flatness. A WCSP PMIC is
  harder to hand-assemble; prefer the QFN BQ25120A option for first builds.
- **Two-sided reflow:** top side first, skin side second (lighter/analog side).
- **RF:** via fence around the RF section and along the feed line; no copper in the
  antenna keep-outs on any layer.
- **Panelization:** add a breakaway rail or mouse-bites with fiducials for assembly;
  the round outline needs a panel to run through a pick-and-place line.
- **Test:** expose small test pads (or a Tag-Connect footprint) for UART0, BOOT, EN,
  3V3, GND so you can flash and debug without the dock.

---

## 10. Build order (how to get this made)

1. **Schematic capture** in KiCad: one sheet per block (MCU, LoRa RF, PMIC/power,
   sensors I2C, display, SD, connectors). Pull manufacturer symbols/footprints;
   for RF, import the SX1262 and antenna vendor reference blocks verbatim.
2. **ERC clean**, then assign footprints and run the BOM.
3. **Stackup + impedance**: set the controlled-impedance stackup with your fab's
   numbers before routing RF.
4. **Place** to the floorplan above: RF corner, module antenna edge, skin-side
   optics, switcher isolated.
5. **Route** power first (wide, star from the PMIC), then RF (short, 50 Ω, fenced),
   then QSPI display (length-matched enough, referenced to L2), then I2C/SD/GPIO.
6. **DRC clean** against the fab rules.
7. **Fab + assembly**: order the 4-layer board and a stencil; assemble, or send to a
   PCBA house.
8. **Bring-up**: power rails first, then program the ESP32-S3 over the dock, then
   bring up I2C sensors one at a time, then LoRa, then the display, then tune the
   LoRa antenna on-wrist with a VNA.

---

## 11. Open risks to close before fab

- Exact ESP32-S3-MINI-1 variant for PSRAM vs. free GPIO (section 4, 8).
- SX1262 matching values and the TCXO vs. XTAL decision confirmed against the
  Semtech reference for your PA/frequency (section 5.2).
- Sub-GHz chip antenna choice, its ground keep-out, and realistic on-wrist range
  (needs the VNA measurement).
- AMOLED module selection: exact driver IC, QSPI vs. SPI, voltage rails it needs,
  and FPC pinout (section 3, 8).
- Whether to keep USB-C on-board or commit to the pogo dock (section 2).
- Antenna co-existence: 2.4 GHz module antenna and the sub-GHz antenna separation
  on a 34 mm board.
