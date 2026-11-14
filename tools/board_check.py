"""Fail the build when a generated board is still the old tonneau layout in disguise.

Checks, against the .boardcheck.json written next to the board:

* no placeholder footprints (the 3x3 mm courtyard boxes, or anything still named PLACEHOLDER)
* every courtyard and pad stays inside the rounded outline
* parts tagged as edge parts sit within edge_max_mm of that edge
* every antenna keepout touches the outline

Usage:
    python tools/board_check.py hardware/main-board/totem-main.kicad_pcb [more boards...]
"""
from __future__ import annotations

import json
import math
import sys
from pathlib import Path

from kiutils.board import Board
from kiutils.items.fpitems import FpRect, FpText
from kiutils.items.gritems import GrArc, GrLine


def _rot(x: float, y: float, deg: float) -> tuple[float, float]:
    a = math.radians(deg or 0.0)
    c, s = math.cos(a), math.sin(a)
    return x * c - y * s, x * s + y * c


def _inside(x: float, y: float, ox: float, oy: float, hw: float, hh: float, r: float, slop: float) -> bool:
    lx, ly = abs(x - ox), abs(y - oy)
    hw, hh, r = hw + slop, hh + slop, max(0.0, r)
    if lx > hw or ly > hh:
        return False
    if r and lx > hw - r and ly > hh - r:
        return (lx - (hw - r)) ** 2 + (ly - (hh - r)) ** 2 <= r * r + 1e-6
    return True


def _ref(fp) -> str:
    props = fp.properties or {}
    if props.get("Reference"):
        return props["Reference"]
    for g in fp.graphicItems:
        if isinstance(g, FpText) and g.type == "reference" and g.text and not g.text.startswith("${"):
            return g.text
    return fp.entryName or "?"


def _is_placeholder(fp) -> bool:
    name = f"{fp.libraryNickname or ''}:{fp.entryName or ''}"
    if "PLACEHOLDER" in name.upper():
        return True
    desc = (fp.description or "").lower()
    if "courtyard-only placeholder" in desc or "placeholder for" in desc:
        return True
    for g in fp.graphicItems:
        if isinstance(g, FpText) and "PLACEHOLDER" in (g.text or "").upper():
            return True
    if not fp.pads:
        return True
    return False


def _corners(fp) -> list[tuple[float, float]]:
    ang = fp.position.angle or 0.0
    out = []
    for pad in fp.pads:
        hx, hy = (pad.size.X or 0) / 2, (pad.size.Y or 0) / 2
        px, py = pad.position.X, pad.position.Y
        for sx, sy in ((-hx, -hy), (hx, -hy), (hx, hy), (-hx, hy)):
            rx, ry = _rot(sx, sy, pad.position.angle or 0.0)
            gx, gy = _rot(px + rx, py + ry, ang)
            out.append((fp.position.X + gx, fp.position.Y + gy))
    for g in fp.graphicItems:
        if isinstance(g, FpRect) and g.layer in ("F.CrtYd", "B.CrtYd"):
            for x, y in ((g.start.X, g.start.Y), (g.end.X, g.start.Y), (g.end.X, g.end.Y), (g.start.X, g.end.Y)):
                gx, gy = _rot(x, y, ang)
                out.append((fp.position.X + gx, fp.position.Y + gy))
    if not out:
        out.append((fp.position.X, fp.position.Y))
    return out


def _outline_bbox(board: Board) -> tuple[float, float, float, float]:
    xs, ys = [], []
    for g in board.graphicItems:
        if getattr(g, "layer", None) != "Edge.Cuts":
            continue
        if isinstance(g, GrLine):
            xs += [g.start.X, g.end.X]
            ys += [g.start.Y, g.end.Y]
        elif isinstance(g, GrArc):
            xs += [g.start.X, g.end.X, g.mid.X]
            ys += [g.start.Y, g.end.Y, g.mid.Y]
    if not xs:
        raise SystemExit("no Edge.Cuts geometry")
    return min(xs), min(ys), max(xs), max(ys)


def check_board(pcb: Path) -> list[str]:
    rules_path = pcb.with_suffix(".boardcheck.json")
    if not rules_path.exists():
        return [f"{pcb.name}: missing {rules_path.name} (regenerate with hardware/gen/build.py)"]
    rules = json.loads(rules_path.read_text())
    board = Board.from_file(str(pcb))
    ox, oy = rules["origin"]
    w, h = rules["size"]
    hw, hh = w / 2.0, h / 2.0
    radius = float(rules.get("radius") or 0.0)
    problems = []

    x0, y0, x1, y1 = _outline_bbox(board)
    if abs((x0 + x1) / 2 - ox) > 0.6 or abs((y0 + y1) / 2 - oy) > 0.6:
        problems.append(f"outline center {(x0+x1)/2:.2f},{(y0+y1)/2:.2f} is not the rules origin {ox},{oy}")
    if abs((x1 - x0) - w) > 0.6 or abs((y1 - y0) - h) > 0.6:
        problems.append(f"outline size {x1-x0:.2f}x{y1-y0:.2f} mm does not match rules {w}x{h}")

    by_ref = {}
    for fp in board.footprints:
        ref = _ref(fp)
        by_ref[ref] = fp
        if _is_placeholder(fp):
            problems.append(f"{ref} still has a placeholder footprint ({fp.libraryNickname}:{fp.entryName})")
            continue
        for x, y in _corners(fp):
            if not _inside(x, y, ox, oy, hw, hh, radius, 0.2):
                problems.append(f"{ref} extends outside the outline at ({x - ox:.2f}, {y - oy:.2f}) mm from center")
                break

    for ref, edge in (rules.get("edge_parts") or {}).items():
        fp = by_ref.get(ref)
        if fp is None:
            problems.append(f"edge part {ref} is not on the board")
            continue
        relx, rely = fp.position.X - ox, fp.position.Y - oy
        dist = {"x+": hw - relx, "x-": relx + hw, "y+": hh - rely, "y-": rely + hh}.get(edge)
        if dist is None:
            problems.append(f"{ref} has unknown edge tag {edge}")
        elif dist > float(rules.get("edge_max_mm", 4.0)) or dist < -0.3:
            problems.append(f"{ref} is {dist:.2f} mm from the {edge} edge (limit {rules.get('edge_max_mm')} mm)")

    wanted = set(rules.get("antenna_keepouts") or [])
    seen = set()
    for zone in board.zones:
        name = zone.name or ""
        if not name.startswith("keepout "):
            continue
        label = name[len("keepout "):]
        if label not in wanted:
            continue
        seen.add(label)
        pts = [p for poly in zone.polygons for p in poly.coordinates]
        if not pts:
            problems.append(f"keepout {label} has no polygon")
            continue
        xs = [p.X for p in pts]
        ys = [p.Y for p in pts]
        touches = (
            min(xs) <= ox - hw + 0.2 or max(xs) >= ox + hw - 0.2
            or min(ys) <= oy - hh + 0.2 or max(ys) >= oy + hh - 0.2
        )
        if not touches:
            problems.append(f"antenna keepout '{label}' does not touch the outline")
    for label in sorted(wanted - seen):
        problems.append(f"antenna keepout '{label}' is missing from the board")
    return problems


def main(argv: list[str]) -> int:
    if len(argv) < 2:
        print("usage: board_check.py BOARD.kicad_pcb ...", file=sys.stderr)
        return 2
    bad = 0
    for arg in argv[1:]:
        problems = check_board(Path(arg))
        if problems:
            bad += 1
            print(f"{arg}: FAIL")
            for p in problems:
                print(f"  {p}")
        else:
            print(f"{arg}: ok")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
