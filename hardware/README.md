# hardware/

KiCad design for TOTEM Rev C, generated from code. Do not hand-edit the generated files until the
design is handed over to the GUI; change `gen/design_totem.py` or `gen/boardgen.py` and rebuild.

The main board is a 44 mm square, 6-layer, 0.8 mm. In1.Cu is a ground pour and In4.Cu is a 3.3 V
pour. Compute is a bare ESP32-S3R8, a W25Q128JVP, and a 2.4 GHz chip antenna. The bottom center
is a battery pocket. Antenna keep-outs touch the outline: Wi-Fi at 3 o'clock, LoRa at 6 o'clock,
GNSS at 12 o'clock. Passive reference designators are hidden. The QFN-56 pad width is 0.18 mm so
the 0.40 mm pitch has a 0.22 mm gap. `kicad-cli` reads the project rules (0.10 mm clearance,
0.10 mm hole clearance, no solder-mask web).

`python tools/board_check.py hardware/main-board/totem-main.kicad_pcb hardware/sensor-flex/totem-sensor-flex.kicad_pcb`
fails if a footprint is still a placeholder, if copper leaves the outline, if an edge part sits
too far inside, or if an antenna keep-out does not touch the edge.

ERC (`kicad-cli sch erc`, errors only) has four deliberate items. AXP2101 IRQ is open-collector
and the PCF8563 `~{INT}` symbol is typed Output, so their open-drain wire-OR is reported as
pin-to-pin. The IMU MISO translator output and the NFC MISO output share SPI_MISO and only one
is enabled at a time, which KiCad also reports as pin-to-pin. The VDD_SPI and VDDA power-flag
symbols report "pin not connected" even though those nets have parts on them.

DRC is not fabrication-clean. After `gen/route.py`, `kicad-cli pcb drc --severity-error` on the
main board reported 1252 errors and 279 unconnected items: about 502 clearance, 199 shorts,
199 solder-mask bridges, 199 hole-clearance, 64 keep-out, and 61 courtyard overlaps (the FH12
display connector courtyard still covers nearby passives). The project rules are the ones the
CLI printed (0.10 mm clearance). BHI260AP pad centers are reconstructed from the bottom-view
figure at 0.40 mm pitch because the land-pattern drawing did not extract as numbers. MAX86141 A1
is the VLED bump, the left end of row A in the bump-side-down figure. Do not send this board to
fab until the remaining shorts and the BHI land pattern are checked on the drawings.

```
gen/kigen.py          schematic-as-code library (kiutils): parts -> hierarchical .kicad_sch, netlist export,
                      pin-by-pin verification against the design intent, geometric short detection
gen/boardgen.py       board seeding: outline, copper layers, nets, placed + flipped footprints, keep-outs, floorplans
gen/design_totem.py   THE DESIGN: every part, pin and net of the main board and the sensor flex
gen/build.py          regenerate everything
main-board/           totem-main.kicad_pro/.kicad_sch (+7 sheets), .kicad_pcb, .net, .pdf, .layout.pdf, .bom.xml
sensor-flex/          totem-sensor-flex.* (same set)
```

Regenerate (needs KiCad 7+ `kicad-cli` and `pip install kiutils`):

```bash
python hardware/gen/build.py
```

## Hand-over to the GUI (KiCad 8+ or KiCad 10 + Konnect on the Mac)

1. Open `main-board/totem-main.kicad_pro`; KiCad upgrades the file format on save.
2. Run ERC. Expected: no errors; warnings about the three PLACEHOLDER symbols' pin types are acceptable until they are replaced.
3. Replace the placeholders (BHI260AP, nPM1300, AFE4500) with datasheet symbols and footprints; the nets stay.
4. Fill every `TBD` value from the Semtech / ST / antenna reference designs.
5. Open the board: outline, stackup, nets and placement are seeded; the passives sit in per-block grids. Route power, then RF, then QSPI, then the rest; run DRC.
6. Same for `sensor-flex/`.

Verification status is in `docs/pcb-design-spec-revB.md` §0.
