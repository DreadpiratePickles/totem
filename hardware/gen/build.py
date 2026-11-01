"""Generate the TOTEM KiCad projects, export netlists / PDFs / BOMs, and verify connectivity.

    python build.py            # writes ../main-board and ../sensor-flex
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from design_totem import flex_design, main_design  # noqa: E402
from boardgen import FLEX_SPEC, MAIN_SPEC, build_board, export_board_pdf  # noqa: E402
from kigen import export_bom, export_netlist, export_pdf, read_netlist, verify, write_project  # noqa: E402

HERE = Path(__file__).resolve().parent


def build(design, spec, out: Path) -> int:
    root = write_project(design, out)
    net = export_netlist(root)
    nets = read_netlist(net)
    problems = verify(design, nets)
    export_pdf(root)
    export_bom(root)
    board = build_board(design, net, spec, out / f"{design.name}.kicad_pcb")
    export_board_pdf(board)
    print(f"{design.name}: {len(design.parts)} parts, {len(nets)} nets -> {out}")
    for p in problems:
        print("  PROBLEM:", p)
    return len(problems)


if __name__ == "__main__":
    bad = build(main_design(), MAIN_SPEC, HERE.parent / "main-board") + build(flex_design(), FLEX_SPEC, HERE.parent / "sensor-flex")
    sys.exit(1 if bad else 0)
