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

## Status (2026-11-01)

Design phase. Core architecture and component selection are locked. The neuromotor
software pipeline runs on a dev machine. No hardware has been built.

- Component selection and the electrical design are specified (`docs/`).
- The case shape changed (2026-11-08): the custom Richard-Mille tonneau was dropped as over
  budget for a **square case + square display**. Panel chosen: 2.16″ 480×480 square AMOLED —
  see [`docs/display-square-panel-selection.md`](docs/display-square-panel-selection.md).
- Meta's neuromotor repo is set up and running on the dev Mac (Route 0); the gesture
  eval notebook is the next thing to run.
- **Deferred:** generating the actual KiCad schematic/PCB files (needs a KiCad
  automation toolchain), and the full case/mechanical spec (held because the EMG
  strap changes it).

---

## Locked decisions

| Area | Decision |
|---|---|
| Compute | ESP32-S3-MINI-1 (2.4GHz WiFi/BLE, in-module antenna) |
| Radios | LoRa SX1262 + ESP32-S3 2.4GHz only (NFC and sub-GHz CC1101 dropped) |
| Antennas | No external antennas: 2.4GHz in-module, LoRa on an integrated chip antenna |
| Sensors | BMI270 (accel+gyro), MAX86141 (HR/SpO2), MAX30208 (temp), BMP390 (altimeter), VEML7700 (light), optional ECG — custom-board intent; the T-Watch Ultra dev board differs, and Rev-C upgrades are tracked in `docs/hardware-bom-reconciliation.md` |
| Storage | microSD + RTC |
| Display | **2.16" 480×480 square QSPI AMOLED** (CO5300 driver, CST9220 I²C touch); supersedes the ~2.0" 410×502 rectangular panel. See `docs/display-square-panel-selection.md` |
| Case | **Square** (custom tonneau dropped — tooling over budget); ~47–50 mm realistic width for the 2.16" panel, always-on display. Outline `[MEASURE]` — pending the panel 2D drawing + caliper |
| Power | BQ25120A PMIC, ~1000 mAh cell → ~5 days mixed use |
| PCB | 4-layer, **square outline** (was tonneau), integrated antennas |
| Neuromotor | Phase 2: 16-ch bipolar dry-electrode strap + 2× ADS1299 AFE; reuse Meta's generic models; distilled gestures on-device, handwriting/wrist on phone |

---

## The plan

**Phase 1 — Core watch**
1. Prototype on dev boards per `docs/prototype-bom.md`.
2. Lay out the custom tonneau PCB per `docs/pcb-design-spec.md`.
3. Machine the RM-size tonneau case; assemble; bring up firmware; LoRa + MeshCore mesh
   first.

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
