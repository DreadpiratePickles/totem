# TOTEM

A wrist-worn device that fuses four things nothing else combines: **off-grid
encrypted mesh messaging, a full wellness sensor suite, a neuromotor interface you
control with your muscles, and a hacker-grade RF/compute core** — housed in a
~2.16″-class square case (the custom Richard-Mille-size tonneau was dropped as over budget).

> The design documents in `docs/` use the earlier working name **WRAITH**. TOTEM is
> the current project name; the engineering is the same.

This repo holds all the design work and the plan to date. Nothing is built yet; this
is the design and research phase.

---

## What it is

1. **Off-grid comms.** LoRa mesh over an SX1262 radio running **MeshCore** (MIT-licensed),
   with **Reticulum/LXMF** reachable by putting the watch in RNode-modem mode for a paired
   phone: encrypted text and position with no cell network, miles of range. (Not on the
   Meshtastic network — see `docs/adr/0001-mesh-stack.md`.)
2. **Connected comms.** WiFi and BLE from an ESP32-S3.
3. **Wellness watch.** Heart rate and SpO2, accelerometer + gyroscope, skin
   temperature, barometric altimeter, ambient light, optional single-lead ECG.
4. **Neuromotor interface (Phase 2).** Surface EMG read at the wrist, decoded into
   gestures, air-handwriting, and continuous wrist control, built on Meta's open
   generic neuromotor models.

The signature payoff is the fusion of the last two halves: **write in the air and
send it over the LoRa mesh** — keyboardless, screenless, off-grid text.

---

## Status (2026-11-14)

Design phase. The Rev C schematic and a placed board are generated from
`hardware/gen/`. Nothing has been fabricated, and the radios are not tuned.

- The case is a square for the 2.16″ 480×480 panel. The custom tonneau is gone.
- Compute is a bare ESP32-S3R8 plus a WSON flash and a chip antenna, not a WROOM module,
  so the top of the board can stay under about 1.2 mm. See `tools/watch_budget.py`.
- The KiCad projects in `hardware/` are generated. Run `python hardware/gen/build.py`, then
  `python tools/board_check.py` on both boards. ERC and DRC notes are in the hardware README.

---

## Locked decisions

| Area | Decision |
|---|---|
| Compute | Bare ESP32-S3R8 (8 MB octal PSRAM in package) + W25Q128JVP 16 MB quad flash + 2.4 GHz chip antenna. The WROOM-1 module was dropped for thickness. The match is not certified. |
| Radios | LoRa SX1262, ESP32-S3 Wi-Fi/BLE, GNSS (MAX-M10S stand-in for MIA-M10Q), NFC (ST25R3911B stand-in for ST25R3916). CC1101 stays dropped. |
| Antennas | Chip antennas on the board edge: Wi-Fi at 3 o'clock, LoRa at 6 o'clock, GNSS at 12 o'clock. NFC is a flex loop. All matches are starting values. |
| Sensors | BHI260AP (IMU hub, kept over the taller BHI385), optional BMM350 and BMP581 on its aux bus, MAX86141 (PPG only, 1.8 V), two TMP117, VEML6035 light. No ECG, no EDA, no heat-flux. |
| Storage | Soldered SD-NAND on its own LDO + RV-3028-C7 RTC (32.768 kHz CLKOUT into GPIO15) |
| Display | **2.16" 480×480 square QSPI AMOLED** (CO5300 driver, CST9220 I²C touch). See `docs/display-square-panel-selection.md` |
| Case | **Square**, 44 mm PCB, external target about 46 × 46 × 9.5 mm. Confirm the outline against the panel drawing. |
| Power | AXP2101, flat pouch about 300 mAh in a bottom pocket. A 1000 mAh cell does not fit this thickness. |
| PCB | 6-layer, 0.8 mm, square outline. Ground on In1, 3.3 V on In4. GPIO3, GPIO45 and GPIO46 are strap pins and have pull-downs only. |
| Neuromotor | Phase 2: 16-ch bipolar dry-electrode strap + 2× ADS1299 AFE; reuse Meta's generic models; distilled gestures on-device, handwriting/wrist on phone |

---

## The plan

**Phase 1 — Core watch**
1. Prototype on dev boards per `docs/prototype-bom.md`.
2. Review the generated square board in `hardware/main-board/` and replace the three
   footprints whose pad maps are still functional (BHI260AP, AXP2101, the ALS).
3. Tune the three antennas, then bring up firmware. LoRa and MeshCore come first.

**Phase 2 — Neuromotor interface**
1. Research sEMG on the dev machine and real sensors (`docs/learn-semg.md`,
   `docs/neuromotor-build-roadmap.md`). Route 0 (run the models) is done.
2. Get real signals on-arm (a used Myo is the fastest route), collect data,
   personalize a model.
3. Build the 16-channel electrode strap + AFE; integrate with the ESP32-S3; stream
   to a phone for the heavy models.

**Phase 3 — The dream**
Air-handwriting into LoRa mesh text; gesture macros; sEMG + IMU + depth fusion;
adaptive personalization.

---

## Immediate next steps

- Run the gesture, handwriting, and wrist eval notebooks; study the outputs.
- Order a sensor (used Myo armband) and start capturing your own sEMG.
- Decide the KiCad toolchain and begin schematic capture from `docs/pcb-design-spec.md`.
- Write the full case/mechanical spec now that the EMG strap scope is clear.

---

## Documents

| File | What it covers |
|---|---|
| [`docs/prototype-bom.md`](docs/prototype-bom.md) | Dev-board prototype shopping list with buy links |
| [`docs/pcb-design-spec.md`](docs/pcb-design-spec.md) | Full custom-PCB design: power, buses, pin map, RF, stackup, floorplan, BOM |
| [`docs/semg-neuromotor-integration.md`](docs/semg-neuromotor-integration.md) | sEMG hardware + model specs (from the paper and the released code) |
| [`docs/neuromotor-build-roadmap.md`](docs/neuromotor-build-roadmap.md) | Every route to test and build the neuromotor interface |
| [`docs/route0-mac-setup.md`](docs/route0-mac-setup.md) | Exact steps to run Meta's models on an Apple Silicon Mac |
| [`docs/learn-semg.md`](docs/learn-semg.md) | sEMG primer: the pipeline, running your own research, and the watch bridge |
| [`docs/pcb-design-spec-revB.md`](docs/pcb-design-spec-revB.md) | Rev B: tonneau main board + caseback sensor flex, generated KiCad projects in `hardware/`, verified vs placeholder parts |
| [`docs/rm-chassis-feasibility.md`](docs/rm-chassis-feasibility.md) | Can the full sensor spec fit the tonneau? Area/height/power budget (`tools/watch_budget.py`), additional components, staged plan |
| [`think2watch/`](think2watch/README.md) | Software: sEMG → gesture → word/command → watch pipeline with a System-1/System-2 decision engine, Ferrum command bridge, UNO Q and Arduino firmware, 32 tests |

---

## Note on third-party work

The neuromotor models and dataset are Meta / CTRL-labs' "generic non-invasive
neuromotor interface," released under CC-BY-NC-4.0 (non-commercial). None of their
code, weights, or data is included in this repo — only our own design docs and
analysis. Any use of their work here is personal and research-only.

## License

Personal project. Not licensed for redistribution.
