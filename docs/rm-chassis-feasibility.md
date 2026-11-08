# Fitting the full sensor spec into a Richard Mille-size tonneau

> **Superseded (2026-11-08):** the custom tonneau case was dropped (tooling over budget) for a **square** case + 2.16" 480×480 square AMOLED. This tonneau area/height study is kept for reference; see `docs/display-square-panel-selection.md`.

*Feasibility pass, 2026-11-01. Numbers marked `~` are datasheet-order estimates for sizing; verify each
against the current datasheet before layout. Regenerate the tables with `python tools/watch_budget.py`.*

## Relation to TOTEM's locked decisions

The README locks an RM 65-01-size tonneau at ~44.5 × 50 × 16 mm. The budget below uses a 50 × 40 × 16 mm
RM 011-class box; the two envelopes differ by a few millimetres of width and the same height, so the
conclusions carry over, with slightly more PCB width available in the RM 65-01 outline. Where the new
part list and the locked table disagree, this document is the proposal:

| area | locked in README | this part list / this study |
|---|---|---|
| IMU | BMI270 | BHI260AP (same 6-axis class, adds the Fuser2 hub) |
| NFC | dropped | ST25R3916 back in; coil under the bezel, card-emulation use only |
| GNSS | optional / DNP | MIA-M10Q included, on-demand duty only |
| PPG | MAX86141 | multi-wavelength via AFE4500 (PPG + EDA in one AFE) or MAXM86161 module |
| EDA, core temperature | not present | AFE4500 electrodes; gSKIN heat flux + MAX30208 pair |
| storage | microSD slot | SD-NAND, soldered (same protocol) |
| battery | ~1000 mAh, ~5 days | ~400 mAh is what the envelope holds with these parts; ~1.8 days |
| case material | unspecified | must be non-conductive for three antennas and the NFC coil |

## Verdict

**Yes, it fits, in the RM 011-class envelope (about 50 × 40 × 16 mm, the same volume class as the locked RM 65-01), with three forced changes.**
The tonneau is thick for a watch, so height is not the problem; usable area is. Two sides of one
44 × 32 mm rigid-flex main board plus a sensor flex on the caseback carry everything at 33 % / 43 %
/ 19 % raw fill, which leaves routing and keepout margin. The 16 mm height closes with 1.5 mm to spare.

The three changes your list needs to make that true:

1. **No physical microSD slot.** A slot is 15 × 14.5 × 1.8 mm and an ingress path. Use SD-NAND
   (a microSD die in an 8 × 6 mm soldered LGA): same SPI/SDIO protocol, same FatFS code, same
   "local data logging" line on the spec sheet.
2. **A ~400 mAh battery, not 1100 mAh.** The LilyGO T-Watch Ultra, whose published spec your first
   nine lines match almost exactly, is 63.5 × 49 × 22 mm around an 1100 mAh cell. The RM pocket
   takes a 35 × 25 × 4.5 mm pouch. Expect ~1.8 days at the duty cycles below, about one day with an
   always-on bright face and wake-word listening.
3. **A non-conductive case body.** Three antennas (2.4 GHz, sub-GHz LoRa, GNSS L1) and an NFC coil
   live inside the case. Titanium or Carbon TPT would detune or kill them. Richard Mille's own
   ceramic and Quartz TPT cases are the right idea; for prototypes, MJF nylon or printed resin, with
   metal only for pushers, electrodes and the caseback ring.

One redundancy to decide: the **BHI260AP is a 6-axis accelerometer + gyroscope** with its own Fuser2
core. Your "high-precision IMU" line is the same part. Keep one unless you specifically want
seismometer-class noise for respiratory rate, and even then a 2 × 2 mm low-noise accelerometer
beside it costs 4 mm², not a second full IMU.

## What the first nine lines already are

The T-Watch Ultra (ESP32-S3R8, 16 MB flash, 8 MB PSRAM, AMOLED with CST9217 touch, SX1262 LoRa,
GNSS, NFC, motion sensing, mic, vibration, microSD, 1100 mAh, IP65) is a shipping, programmable
watch at roughly $78–95. It is the right **Stage 0** platform: run think2watch's Ferrum receiver on
it, prove haptics, display, LoRa SOS and BLE to the phone, and bolt the health sensors on externally
before any custom PCB. Its own hardware docs are the place to confirm the exact GNSS, NFC and haptic
part numbers; the search that found the article did not list them.

## Layout

```
                 12 o'clock  (GNSS chip antenna under non-metal bezel)
          ┌────────────────────────────────────────────┐
          │  NFC coil: flex loop around the display edge │
          │  ┌──────────────────────────────────────┐    │   crystal 1.0
   pusher │  │   1.6–1.9" rect AMOLED + touch       │    │   panel   1.2
   (menu) │  │                                      │    │ ──────────────
          │  └──────────────────────────────────────┘    │   main PCB top:   ESP32-S3 module, BHI260AP,
   pusher │   main rigid-flex 44×32  ·  battery 35×25×4.5 │                   MIA-M10Q, mic, display FPCs
   (select)│                                              │   main PCB bottom: SX1262+TCXO, LoRa antenna,
          │   LoRa chip antenna along the 6 o'clock edge  │                   ST25R3916, PMIC, SD-NAND,
          └────────────────────────────────────────────┘                   RTC, DRV2605, passives
                                                               battery 4.5
   caseback (skin side):                                       sensor flex 1.6:  AFE4500, 4 LEDs + 2 PDs
     ┌───────────────┐  EDA pad ─┐  ┌─ EDA pad                                  under a glass window,
     │ PPG window    │           │  │                                           gSKIN heat flux + 2× MAX30208
     │ (LEDs + PDs)  │   ●  gSKIN │  │  pogo pins ×4 (charge/debug)
     └───────────────┘   ● MAX30208 (skin)  ·  LRA Ø10×3 in a case pocket
```

### Bus map (ESP32-S3)

| bus | devices | notes |
|---|---|---|
| SPI0 (fast) | SX1262, SD-NAND, ST25R3916 | separate chip selects; LoRa DIO1/BUSY on GPIO interrupts |
| SPI1 or I²C0 | BHI260AP | SPI preferred for 1.8 V domain and interrupt-driven Fuser2 events |
| I²C1 | DRV2605L, RV-3028-C7, nPM1300, CST9217 touch, MAX30208 ×2 | one shared 400 kHz bus |
| I²C2 or SPI2 | AFE4500 (PPG/EDA) | own bus so PPG sampling never waits on the UI I²C |
| UART1 | MIA-M10Q | plus EXTINT/TIMEPULSE on GPIO for power-save modes |
| QSPI (LCD) | AMOLED | the ESP32-S3 has no MIPI-DSI; QSPI panels are the practical choice |
| I²S/PDM | MEMS mic | |
| ADC | gSKIN heat-flux | µV-level; use the AFE4500's spare channel or a small 24-bit ADC instead of the SoC ADC |

## Budget tables (generated)

### Envelope: RM 011-class tonneau  50 x 40 x 16 mm external

Usable rigid PCB per layer: 44 x 32 mm = 1408 mm2 (two sides = 2816 mm2).  Battery pocket: 35 x 25 x 4.5 mm ~ 400 mAh.

### Height stack

| layer | mm |
|---|---:|
| sapphire / glass crystal | 1.0 |
| AMOLED + on-cell touch (flex panel) | 1.2 |
| gap / adhesive | 0.3 |
| main PCB top-side components (module is the tallest) | 2.5 |
| main PCB (rigid-flex, 6-8 layer) | 0.8 |
| main PCB bottom-side components | 1.6 |
| battery pouch (400 mAh) | 4.5 |
| sensor caseback flex + optics + heat-flux sensor | 1.6 |
| caseback window / electrodes / wall | 1.0 |
| **total** | **14.5** |

External height 16 mm, stack 14.5 mm -> 1.5 mm margin for case walls/curvature. (A 12 mm RM 035-class case would need the 2.5 mm module replaced by a bare 7x7 SoC and a 3.5 mm battery.)

### Footprint budget

| part | role | footprint mm | mm2 | side | ~mA avg | status |
|---|---|---|---:|---|---:|---|
| BHI260AP | 6-axis IMU + Fuser2 sensor hub | 3.6 x 4.1 x 0.9 | 15 | main-top | 0.8 | listed |
| MIA-M10Q | GNSS receiver | 4.5 x 4.5 x 1 | 20 | main-top | 0.08 | listed |
| SX1262 + TCXO + match | LoRa transceiver | 9 x 9 x 1.2 | 81 | main-bottom | 0.06 | listed |
| ST25R3916 + match | NFC (card emulation + reader) | 8 x 8 x 1 | 64 | main-bottom | 0.02 | listed |
| RV-3028-C7 | RTC (45 nA) | 3.2 x 1.5 x 0.8 | 5 | main-bottom | 0.0001 | listed |
| DRV2605L | haptic driver | 3 x 3 x 0.9 | 9 | main-bottom | 0.006 | listed |
| LRA coin motor | haptic actuator | 10 x 10 x 3 | 100 | case | 0 | needed |
| SD-NAND (soldered microSD) | local storage | 8 x 6 x 1 | 48 | main-bottom | 0.05 | alt |
| ESP32-S3-MINI-1 (Wi-Fi + BLE 5 + MCU) | SoC module, 2.4 GHz antenna on-module | 15.4 x 15.4 x 2.4 | 237 | main-top | 3.5 | listed |
| PDM MEMS mic | digital microphone | 3.5 x 2.7 x 1 | 9 | main-top | 0.1 | listed |
| AFE4500 | PPG + EDA/GSR + optional ECG analog front end | 3 x 3 x 0.7 | 9 | back | 0 | listed |
| PPG optics: 4 LEDs + 2 PDs | multi-wavelength PPG (2 green, red, IR) | 10 x 10 x 1 | 100 | back | 1 | listed |
| EDA electrodes (2) | skin conductance pads | - | 0 | case | 0.15 | listed |
| MAX30208 x2 | skin + ambient temperature (0.1 C) | 4 x 2 x 0.8 | 8 | back | 0.01 | listed |
| gSKIN XM heat-flux | core-temperature estimation | 4.4 x 4.4 x 0.6 | 19 | back | 0.01 | listed |
| Rect AMOLED 1.6-1.9 in + CST9217 touch | display | h=1.2 | 0 | case | 3 | needed |
| Display FPC connectors x2 | panel + touch | 15 x 6 x 1 | 90 | main-top | 0 | needed |
| nPM1300 PMIC + passives | charger, 2 bucks, fuel gauge, ship mode | 10 x 6 x 1.2 | 60 | main-bottom | 0.02 | needed |
| 1.8 V LDO + level shift | 1.8 V sensor domain | 4 x 3 x 0.8 | 12 | main-bottom | 0.01 | needed |
| Li-Po 400 mAh 352545 | battery | h=4.5 | 0 | case | 0 | needed |
| LoRa chip antenna + keepout | sub-GHz antenna | 20 x 8 x 1.5 | 160 | main-bottom | 0 | needed |
| GNSS chip antenna + keepout | L1 antenna, sky side | 12 x 8 x 1.5 | 96 | main-top | 0 | needed |
| NFC coil (flex loop under bezel) | 13.56 MHz antenna | h=0.2 | 0 | case | 0 | needed |
| Pogo-pin connector (4-pin) | charge + debug | 10 x 3 x 2 | 30 | case | 0 | needed |
| Side pushers x2-3 | buttons (RM-style) | - | 0 | case | 0 | needed |
| ESD, passives, test pads | ~200 placements | 14 x 12 x 0.6 | 168 | main-bottom | 0 | needed |
| Wi-Fi sync bursts | power line item only | - | 0 | case | 0.2 | needed |

| board side | used mm2 | available mm2 | fill |
|---|---:|---:|---:|
| main-top | 468 | 1408 | 33% |
| main-bottom | 607 | 1408 | 43% |
| sensor caseback flex | 136 | 720 | 19% |

Rule of thumb: a hand-routed dense wearable board lands at 55-70% fill once routing, keepouts and mechanical holes are in; above ~75% expect a respin.

### Power budget (daily average)

| line | ~mA avg |
|---|---:|
| ESP32-S3-MINI-1 (Wi-Fi + BLE 5 + MCU) | 3.50 |
| Rect AMOLED 1.6-1.9 in + CST9217 touch | 3.00 |
| PPG optics: 4 LEDs + 2 PDs | 1.00 |
| BHI260AP | 0.80 |
| Wi-Fi sync bursts | 0.20 |
| EDA electrodes (2) | 0.15 |
| PDM MEMS mic | 0.10 |
| MIA-M10Q | 0.08 |
| SX1262 + TCXO + match | 0.06 |
| SD-NAND (soldered microSD) | 0.05 |
| ST25R3916 + match | 0.02 |
| nPM1300 PMIC + passives | 0.02 |
| MAX30208 x2 | 0.01 |
| gSKIN XM heat-flux | 0.01 |
| 1.8 V LDO + level shift | 0.01 |
| DRV2605L | 0.01 |
| RV-3028-C7 | 0.00 |
| **total** | **9.0** |

400 mAh / 9.0 mA = ~44 h (~1.8 days). Always-on wake-word listening (+1.5 mA) and a bright always-on display (+5 mA) pull it toward one day.

### Counts

- Items from your spec, as placed parts: 13
- Form changes to make your spec fit: 1 (SD-NAND (soldered microSD))
- Distinct additional component types required: 12
- Plus ~200 passives/ESD placements, 2 PCBs (main rigid-flex + sensor flex), gaskets, crystal, caseback window, strap hardware.

## The additional components, explained

Your list has 13 functional items. To make a watch out of them you add **12 distinct component types**,
one form change (SD-NAND for the slot), and roughly 200 passive/ESD placements:

| # | addition | why it is not optional |
|---|---|---|
| 1 | Main SoC: ESP32-S3 (module or bare S3R8) | your "Wi-Fi + BLE 5.0" line is only a radio; something has to run the UI, the sensor fusion and the Ferrum receiver. The S3 gives all three in one chip, which is why LilyGO uses it |
| 2 | Display: rectangular flexible AMOLED + touch controller | not on your list at all; a tonneau wants a tall rectangle (1.6–1.9 in) |
| 3 | Battery: 400 mAh Li-Po pouch | |
| 4 | PMIC: charger + two bucks + fuel gauge + ship mode (nPM1300 or AXP2101) | plus a 1.8 V LDO for the BHI260AP domain |
| 5 | Haptic actuator (Ø10 × 3 mm LRA) | the DRV2605 is only the driver |
| 6 | 2.4 GHz antenna | on the module if you use ESP32-S3-MINI-1 |
| 7 | Sub-GHz LoRa antenna + 32 MHz TCXO + RF switch | the SX1262 is a bare transceiver |
| 8 | GNSS L1 antenna | the MIA-M10Q has LNA/SAW inside but no antenna |
| 9 | NFC coil on flex | tuned to the ST25R3916 matching network |
| 10 | PPG optics: 2 green + red + IR emitters, 2 photodiodes, glass window | the AFE is electronics only |
| 11 | Two skin electrodes (Ti or 316L) for EDA, plus a skin and an ambient temperature sensor | the heat-flux sensor alone cannot give core temperature |
| 12 | Pogo-pin connector, 2–3 side pushers, gaskets, caseback window, crystal | mechanical and sealing |

Design-level consolidation that makes the area work: the **AFE4500** covers PPG, EDA/GSR and (if you
ever want it) ECG in one ~3 mm part, so two of your sensor lines share one chip and one sensor flex.
If you prefer a module, the MAXM86161 (2.9 × 4.3 mm, LEDs and photodiode integrated, I²C) is the
most obtainable multi-wavelength PPG part, but its lifecycle status differs between distributor
listings, so check before committing.

## Power, in words

Average draw lands near 9 mA. Half of it is the SoC keeping a BLE link and waking for interactions;
a third is the display. Everything you added for sensing (PPG, EDA, IMU hub, temperature) is about
2 mA together. GNSS and LoRa are negligible **only if they are on-demand**: a 10-minute GNSS fix per
day and a handful of LoRa bursts. Continuous GNSS tracking (~12 mA) would halve the battery life on
its own; continuous LoRa receive (~5 mA) nearly so. Design the firmware so the SOS path is
"gesture → confirm → GNSS fix → LoRa beacon", not an always-on tracker.

## Where think2watch plugs in

The watch is the far end of the `FerrumBridge`. A receiver task on the ESP32-S3 parses one
`ferrum.command.v1` JSON object per line (BLE UART service from the phone/host, or Wi-Fi HTTP) and
maps actions to hardware:

| action | watch behaviour |
|---|---|
| `haptic.pulse` | DRV2605 waveform (single / double / buzz) |
| `display.show` | toast on the AMOLED |
| `ui.*`, `notification.dismiss` | UI state machine |
| `text.reply` | BLE to the phone (notification reply) |
| `timer.start`, `media.play_pause`, `audio.mute`, `app.open`, `call.start` | local app or BLE to the phone |
| `sos.trigger` | GNSS fix → LoRa beacon with position + ID, repeat until acked; haptic confirmation |

The sEMG host (UNO Q or laptop) and the watch stay separate devices for now; the watch does not need
to decode EMG. Later, the BHI260AP's wrist gestures can feed the same `DecisionEngine` as a second
gesture source.

## Staged plan

| stage | what | proves |
|---|---|---|
| 0 | T-Watch Ultra + think2watch Ferrum receiver (JSON over BLE/Wi-Fi) | haptics, display, LoRa SOS, BLE to phone, the command schema; nothing custom yet |
| 1 | Sensor caseback flex: AFE4500 + optics + EDA pads + gSKIN + MAX30208, tested on an ESP32-S3 dev board, then strapped under the T-Watch | PPG/EDA/temperature signal quality on a wrist, before any miniaturisation |
| 2 | Custom 44 × 32 rigid-flex main board + 400 mAh cell + printed tonneau (MJF nylon) | the fit, the antennas, thermal and IP sealing |
| 3 | Ceramic / composite case, sapphire crystal, finished pushers | the Richard Mille part |

## Risks and unknowns

- **Antennas in a tonneau.** GNSS and LoRa efficiency inside a 50 × 40 mm case with a hand and a
  display next to them will be poor; expect LoRa range well below open-field claims and GNSS fixes
  that need sky view. Non-metal case body is mandatory.
- **AFE4500 details** (package, LED/PD channel count, EDA range) are from TI's wearable EDA brief,
  not re-read from the datasheet here. Confirm before schematic.
- **Core body temperature** from heat flux is an algorithm, and greenTEG's is licensed. The hardware
  logs heat flux + skin + ambient; the number on the screen is your model.
- **NFC payments are out of reach** for a DIY watch (secure element, network certification). Card
  emulation for door tags, pairing and transit-style tags is realistic.
- **Microphone and IP rating.** An acoustic port needs a waterproof membrane; pogo pins instead of
  USB-C for the same reason.
- **Radio compliance.** Wi-Fi/BLE comes pre-certified on a module; the SX1262 and the NFC reader
  do not. Stay on modules until a production spin.
- **Part lifecycle.** The MAXM86161 shows as both Obsolete and Active across distributors; the
  MAX86176 kit is discontinued. Design the sensor flex so the optical AFE is swappable.

## Sources

- T-Watch Ultra: [CNX Software overview](https://www.cnx-software.com/2026/04/20/lilygo-t-watch-ultra-an-ip65-rated-esp32-s3-smartwatch-with-2-01-inch-amoled-lora-and-gnss/), [LilyGO product page](https://lilygo.cc/en-us/products/t-watch-ultra), [LilyGO wiki](https://wiki.lilygo.cc/get_started/en/Wearable/T-Watch%20Ultra/T-Watch%20Ultra.html)
- Multi-wavelength PPG: [MAXM86161 datasheet](https://www.mouser.com/datasheet/2/256/MAXM86161-1667859.pdf), [MAXM86161EVSYS](https://www.analog.com/en/resources/evaluation-hardware-and-software/evaluation-boards-kits/maxm86161evsys.html), [MAX86176 EV kit (discontinued)](https://www.digikey.my/en/products/detail/analog-devices-inc-maxim-integrated/MAX86176EVKIT/19530819)
- EDA/GSR: [TI SBAA556, wrist-worn EDA with the AFE4500](https://www.ti.com/document-viewer/lit/html/SBAA556), [ProtoCentral tinyGSR](https://protocentral.com/product/protocentral-tinygsr-gsr-eda-digital-output-sensor-board-qwiic-stemma-qt), [MikroE GSR Click](https://www.mouser.lt/mikroelektronika-mikroe-2860-gsr-click)
- Core temperature: [greenTEG gSKIN XU integration kit](https://www.medicaldevice-network.com/products/gskin-xu-integration/), [greenTEG application note](https://www.eoc-inc.com/wp-content/uploads/2018/10/greenTEG/application-note-Core-Body-Temperature-Measurement-1605.pdf), [gSKIN product summary](https://eoc-inc.com/heat-flux-radiation-sensors/gskin-product-summary)
