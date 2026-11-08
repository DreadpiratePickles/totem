# TOTEM — what's next (hardware-phase handoff)

Written 2026-11-05 as a handoff to the next working session, which will run on a machine with
**KiCad** and **ESP-IDF** installed (this session had neither, so it took the project as far as the
simulator + design phase allows). Read this first, then the two track sections.

## Where we are

- **Simulator milestone is complete.** The full firmware (R1–R7 remediation) + the web companion
  (R8a–R8d) + a whole-codebase security audit are all shipped on the **`dalia`** trunk. C++ **462/462**,
  web/Node **37/37**. Every cycle is a `checkpoint/NN` tag.
- **`main` is untouched at `2f87f3f`** — reserved for the owner's think-to-watch feature. **All work
  stays on `dalia`; never promote to `main` without being told.**
- **Rev C hardware BOM is decided** (`docs/pcb-rev-c-bom.md`): ESP32-S3R8 (8 MB octal / 16 MB flash),
  MeshCore mesh, sealed pogo dock, BHI260AP smart-hub IMU, MAX86141 PPG-only, soldered SD-NAND, add
  ALS, AXP2101 PMU, PCF8563 RTC, 500 mAh+, MIA-M10Q GNSS, ST25R3916 NFC.
- **Open micro-decision:** keep or drop the Rev B `ADS1220` heat-flux core-temp path. Recommendation:
  **drop** (skin TMP117 feeds the ECTemp model fine for a rest/recovery watch).

The honest status of the owner's finish line — *"PCB designed AND the firmware proven to run on the
hardware"* — is in `docs/firmware-hardware-feasibility.md`: the firmware's logic is proven in sim and
cleanly seam-isolated, so the remaining work is drop-in, but **none of the hardware-facing driver
code exists yet** and **nothing has run on silicon**. That is what the next session does.

## First thing on the new machine — verify the toolchain

```bash
kicad-cli version          # need KiCad 7+ (8+ to run ERC/DRC in the GUI)
python3 -c "import kiutils" # pip install kiutils
idf.py --version            # need ESP-IDF v6.1
```

For Phase-1 bring-up prefer the **Waveshare ESP32-S3-Touch-AMOLED-2.16** (ESP32-S3R8 8 MB/16 MB +
AXP2101 + the chosen **480×480 CO5300 square panel + CST9220 touch**) — it matches *both* the Rev C
MCU/PMU and the new display, so firmware proves out on real silicon **before** the custom board is
fabricated. (A LilyGo T-Watch Ultra matches the MCU/memory but carries the old **410×502 rectangular**
panel, so it no longer matches the display.) See `docs/display-square-panel-selection.md`.

Key docs to orient from: `docs/firmware-hardware-feasibility.md` (traceability + verdict),
`docs/pcb-rev-c-bom.md` (the BOM), `docs/hardware-bom-reconciliation.md`, `docs/firmware-os-architecture-spec.md`,
`docs/firmware-completion-roadmap.md`. Repo layout: `firmware/` (C++ OS + sim), `web/` (companion),
`hardware/` (KiCad, generated from `hardware/gen/design_totem.py`).

**Workflow (unchanged):** branch off `dalia` → work → PR against `dalia` → FF-push `dalia` to the tip
(GitHub auto-merges) → tag `checkpoint/NN`. Keep the C++ suite and web tests green. Never touch `main`.

## Track A — PCB to fab-ready (KiCad)

The board is design-as-code: edit `hardware/gen/design_totem.py`, never the generated files by hand.

1. **Edit `design_totem.py` to the Rev C BOM:**
   - Module → ESP32-S3R8 (WROOM-1-N16R8-class or bare S3R8 + octal PSRAM); **repin the PDM mic off
     IO33/IO34 and the AFE control off IO36/IO37** (octal PSRAM claims GPIO33–37) onto free GPIOs.
   - Swap AFE4500 → **MAX86141** (optical AFE: green/IR LED drivers + photodiode front-end; PPG-only,
     no ECG/EDA electrodes); **drop the ADS1220 heat-flux** block unless keeping it.
   - **Add an ALS** (VEML7700-class, I²C) for auto-brightness.
   - nPM1300 → **AXP2101**; PCF85063A → **PCF8563**; battery → 500 mAh+; finalize **MIA-M10Q** and
     **ST25R3916**.
2. **Regenerate:** `python hardware/gen/build.py` (needs kicad-cli + kiutils).
3. **Replace the placeholder symbols/footprints** (BHI260AP, AXP2101, MAX86141) with datasheet parts;
   the generator's nets stay.
4. **Fill the TBD RF values** (LoRa PA/LNA/antenna match, GNSS match, NFC filter/match, PMU rail-set
   resistors) from the vendor reference designs.
5. **Open in KiCad 8+, run ERC then DRC**, fix, and route (power → RF → QSPI → rest). Repeat for the
   sensor flex. Close the Rev B spec §10 risks (antenna in a metal-free tonneau, shared-SPI link
   budget, panel FPC pinout).

## Track B — prove the software on hardware (ESP-IDF)

The payoff of simulator-first: real drivers drop in behind the existing HAL seams without touching
services. Bring up on the **T-Watch Ultra first**.

1. **Add an ESP-IDF build** alongside the host CMake (the host sim build stays the test oracle). Pull
   in LVGL 9.6 (esp_lvgl_port) + NimBLE. Add the IDF-6.0 Picolibc build check.
2. **Write real drivers behind each seam, in this order** (each replaces a sim fake; keep the host
   tests green):
   1. `IClock` / `IBoard` basics, then **`IDisplay`** (CO5300 QSPI) + **`ITouch`** (CST-class) — get
      the UI on screen and **measure the 480×480 QSPI frame rate** (the #1 unknown).
   2. **`ICrown`/buttons**, **`IHaptics`** (DRV2605).
   3. **`IPower`** (AXP2101) — add the `IPower` interface (none exists yet); real fuel gauge replaces
      the hard-coded mAh.
   4. **`IScanSource`/`ICaptureSource`** (ESP32 promiscuous BLE + Wi-Fi via NimBLE + Wi-Fi driver).
   5. **`IMeshStack`** → the MeshCore adapter on **SX1262** (SPI + BUSY/DIO1/RST), and make
      `RadioArbiter` real (mode switching MeshCore ↔ RNode).
   6. **`IMotionHub`** (BHI260AP) + migrate `FallGait` to hub events; **`ISensorSource`** (MAX86141
      PPG + TMP117 + the new ALS); add an `IAmbientLight` seam (or an ALS field) for auto-brightness.
   7. New **`IGnss`** (MIA-M10Q) and **`INfc`** (ST25R3916) interfaces + drivers.
3. **Wire the real security path:** swap the live `SecurityService` from `SimSealer` to `RealSealer`,
   seed identity from the **TRNG** (remove `Identity::deterministic` in production), and plan Secure
   Boot v2 / flash encryption / eFuse key storage.
4. **Migrate the single-threaded sim loop to FreeRTOS tasks** per the os-arch spec, watching the
   per-tick budgets against radio IRQs and LVGL flush.

## Definition of done (owner's finish line)

1. **PCB designed:** Rev C `design_totem.py` regenerated, placeholders replaced, TBD filled, ERC +
   DRC clean → fab-ready Gerbers.
2. **Software proven on hardware:** an ESP-IDF build running the core flows (face UI, mesh send/recv,
   armory scan, wellness, sealed-log export, flashing) on the T-Watch Ultra, with the QSPI frame
   rate, SPI/radio timing, and battery life measured — then ported to the custom Rev C board.

Until step 2 produces a measured ESP-IDF build, "it runs on the hardware" stays unproven by
construction — but nothing in the firmware's structure blocks it, and these two tracks are the map.

## Risks to close on the bench (from feasibility §4)

480×480 QSPI LVGL frame rate (unmeasured, biggest unknown) · shared-SPI link budget (LoRa + NFC + SD
+ IMU on one bus vs. AFE sample timing) · four-antenna coexistence in a metal-free tonneau · real
battery life on 500 mAh with LoRa TX + GPS · FreeRTOS task-budget headroom.
