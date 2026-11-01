# hardware/

KiCad design for TOTEM Rev B, generated from code. Do not hand-edit the generated files until the
design is handed over to the GUI; change `gen/design_totem.py` or `gen/boardgen.py` and rebuild.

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
