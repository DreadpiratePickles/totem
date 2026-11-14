# hardware/

KiCad design for TOTEM Rev C, generated from code. Do not hand-edit the generated files until the
design is handed over to the GUI; change `gen/design_totem.py` or `gen/boardgen.py` and rebuild.

The main board is a 44 mm square, 4-layer, 0.6 mm. Compute is a bare ESP32-S3R8, a W25Q128JVP,
and a 2.4 GHz chip antenna. The bottom center is a battery pocket. Antenna keep-outs touch the
outline: Wi-Fi at 3 o'clock, LoRa at 6 o'clock, GNSS at 12 o'clock.

`python tools/board_check.py hardware/main-board/totem-main.kicad_pcb hardware/sensor-flex/totem-sensor-flex.kicad_pcb`
fails if a footprint is still a placeholder, if copper leaves the outline, if an edge part sits
too far inside, or if an antenna keep-out does not touch the edge.

ERC on the generated schematics is clean of connectivity errors except one deliberate one: the
RTC and PMIC interrupt pins are both typed Output by their symbols, and they are wire-OR'd because
both are open-drain. KiCad reports that as an output-to-output error. The netlist check in
`build.py` does not. Two power-flag pins also report "pin not connected" even though those nets
have parts on them; treat that as a generator artifact until it is reproduced in the GUI.

DRC is not clean, and this report is from `kicad-cli pcb drc` on the generated main board:
about 354 unconnected items (the board is placed, not routed), about 122 overlapping courtyards
in the passive grids, and a large set of pad-gap and solder-mask hits on the 0.4 mm QFN. The
project file asks for 0.15 mm clearance and no solder-mask web, which is what that pitch needs;
the CLI still reported those hits against its built-in defaults. Do not treat this board as
fabrication-ready until it is routed and those three footprints are redrawn.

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
