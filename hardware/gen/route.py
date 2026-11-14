"""Fan GND and 3V3 out to the planes, then route every other net on a grid.

Freerouting 2.1 reads the Specctra export but then fails every connection with
"the maze search algorithm could not be created", so it is not the router that
lands copper. This script is. GND and 3V3 are not traced: each SMD pad gets a
short track and a through via, and the In1.Cu / In4.Cu pours tie those vias
together when KiCad fills the zones.

    python route.py ../main-board/totem-main.kicad_pcb
"""
from __future__ import annotations

import heapq
import math
import sys
import uuid
from pathlib import Path

import numpy as np
from kiutils.board import Board
from kiutils.items.brditems import Segment, Via
from kiutils.items.common import Position
from kiutils.items.fpitems import FpText
from kiutils.items.zones import Zone

POWER = {"GND", "3V3"}
SHARED = -32000
LAYERS = ["F.Cu", "In2.Cu", "In3.Cu", "B.Cu"]
STEP = 0.125
HALO = 0.16
VIA_R = 0.45


def uid() -> str:
    return str(uuid.uuid4())


def net_of(pad) -> str:
    return pad.net.name if pad.net is not None else ""


def rot(x: float, y: float, deg: float) -> tuple[float, float]:
    a = math.radians(deg or 0.0)
    c, s = math.cos(a), math.sin(a)
    return x * c - y * s, x * s + y * c


def pad_world(fp, pad) -> tuple[float, float, float, float, float, float, str]:
    """Axis-aligned copper box, center, and the copper layer the pad sits on."""
    ang = fp.position.angle or 0.0
    x, y = rot(pad.position.X, pad.position.Y, ang)
    x += fp.position.X
    y += fp.position.Y
    a = math.radians(ang)
    c, s = math.cos(a), math.sin(a)
    hx, hy = abs(pad.size.X) / 2, abs(pad.size.Y) / 2
    corners = [(x + dx * c - dy * s, y + dx * s + dy * c) for dx in (-hx, hx) for dy in (-hy, hy)]
    xs = [p[0] for p in corners]
    ys = [p[1] for p in corners]
    if pad.type in ("thru_hole", "np_thru_hole"):
        layer = "*"
    else:
        layer = "B.Cu" if fp.layer == "B.Cu" else "F.Cu"
    return min(xs), min(ys), max(xs), max(ys), x, y, layer


def fanout(board: Board) -> None:
    """Stitch every GND and 3V3 SMD pad to the planes with a via that misses other pads."""
    code = {n.name: n.number for n in board.nets}
    pads = []
    for fp in board.footprints:
        for pad in fp.pads:
            name = net_of(pad)
            if not name:
                continue
            pads.append((name, pad_world(fp, pad), pad.type))
    keepouts = []
    for zone in board.zones:
        if isinstance(zone, Zone) and zone.name.startswith("keepout") and zone.polygons:
            xs = [p.X for p in zone.polygons[0].coordinates]
            ys = [p.Y for p in zone.polygons[0].coordinates]
            keepouts.append((min(xs), min(ys), max(xs), max(ys)))
    taken: list[tuple[float, float]] = []

    def clear_of_pads(x: float, y: float, own: tuple[float, float]) -> bool:
        if any((x - tx) ** 2 + (y - ty) ** 2 < 0.8 ** 2 for tx, ty in taken):
            return False
        for _name, (x0, y0, x1, y1, px, py, _layer), _typ in pads:
            if abs(px - own[0]) < 0.02 and abs(py - own[1]) < 0.02:
                continue
            if x0 - 0.55 <= x <= x1 + 0.55 and y0 - 0.55 <= y <= y1 + 0.55:
                return False
        if any(x0 <= x <= x1 and y0 <= y <= y1 for x0, y0, x1, y1 in keepouts):
            return False
        return 76.0 < x < 124.0 and 76.0 < y < 124.0

    def clear_segment(x0: float, y0: float, x1: float, y1: float, own: tuple[float, float]) -> bool:
        for i in range(1, 6):
            t = i / 6
            if not clear_of_pads(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, own):
                return False
        return True

    placed = 0
    for name, (x0, y0, x1, y1, px, py, layer), typ in pads:
        if name not in POWER or typ != "smd" or layer == "*":
            continue
        ax = ay = 0.0
        for oname, (_a, _b, _c, _d, ox, oy, _l), _t in pads:
            if oname == name or (ox - px) ** 2 + (oy - py) ** 2 > 4.0:
                continue
            ax += px - ox
            ay += py - oy
        if ax == 0 and ay == 0:
            ax, ay = 100.0 - px, 100.0 - py
        norm = math.hypot(ax, ay) or 1.0
        ax, ay = ax / norm, ay / norm
        spot = None
        for dist in (0.55, 0.85, 1.15, 1.5, 2.0):
            for sweep in (0, 25, -25, 50, -50, 90, -90, 140, -140, 180):
                a = math.radians(sweep)
                c, s = math.cos(a), math.sin(a)
                x = px + (ax * c - ay * s) * dist
                y = py + (ax * s + ay * c) * dist
                if clear_of_pads(x, y, (px, py)) and clear_segment(px, py, x, y, (px, py)):
                    spot = (x, y)
                    break
            if spot:
                break
        if spot is None:
            continue
        taken.append(spot)
        placed += 1
        n = code[name]
        board.traceItems.append(Segment(start=Position(px, py), end=Position(*spot), width=0.25, layer=layer, net=n, tstamp=uid()))
        board.traceItems.append(Via(position=Position(*spot), size=0.45, drill=0.25, layers=["F.Cu", "B.Cu"], net=n, tstamp=uid()))
    print(f"fanout vias {placed}")


class Grid:
    def __init__(self, board: Board):
        xs, ys = [], []
        for g in board.graphicItems:
            if getattr(g, "layer", None) != "Edge.Cuts":
                continue
            for attr in ("start", "end", "mid"):
                p = getattr(g, attr, None)
                if p is not None:
                    xs.append(p.X)
                    ys.append(p.Y)
        self.x0 = min(xs) - STEP
        self.y0 = min(ys) - STEP
        self.w = int((max(xs) - self.x0) / STEP) + 3
        self.h = int((max(ys) - self.y0) / STEP) + 3
        # 0 free, >0 owned by that net index, -1 keepout, -3 shared clearance.
        self.owner = np.zeros((4, self.h, self.w), np.int16)
        self.keep = np.zeros((self.h, self.w), np.uint8)
        self.keep_nets: set[int] = set()
        present = {layer.name for layer in board.layers}
        # Plane layers (In1, In4 on the 6-layer main board) are not in LAYERS,
        # so the router never draws a signal trace across a pour.
        self.allowed = {i for i, name in enumerate(LAYERS) if name in present}

    def ix(self, x: float) -> int:
        return int(round((x - self.x0) / STEP - 0.5))

    def iy(self, y: float) -> int:
        return int(round((y - self.y0) / STEP - 0.5))

    def xy(self, ix: int, iy: int) -> tuple[float, float]:
        return self.x0 + (ix + 0.5) * STEP, self.y0 + (iy + 0.5) * STEP

    def inside(self, ix: int, iy: int) -> bool:
        return 0 <= ix < self.w and 0 <= iy < self.h

    def cells_in(self, x0, y0, x1, y1, grow: float):
        ix0 = max(0, self.ix(x0 - grow))
        iy0 = max(0, self.iy(y0 - grow))
        ix1 = min(self.w - 1, self.ix(x1 + grow))
        iy1 = min(self.h - 1, self.iy(y1 + grow))
        for iy in range(iy0, iy1 + 1):
            cy = self.y0 + (iy + 0.5) * STEP
            if cy < y0 - grow or cy > y1 + grow:
                continue
            for ix in range(ix0, ix1 + 1):
                cx = self.x0 + (ix + 0.5) * STEP
                if x0 - grow <= cx <= x1 + grow:
                    yield iy, ix


def layer_index(name: str) -> int:
    return LAYERS.index(name) if name in LAYERS else 0


def prepare(board: Board, grid: Grid, names: dict[str, int]) -> dict[int, list[list[tuple[int, int, int]]]]:
    """Paint pads, fanout copper and keep-outs. Returns each net's pad terminal cells."""
    terminals: dict[int, list[list[tuple[int, int, int]]]] = {}
    pads = []
    for fp in board.footprints:
        for pad in fp.pads:
            name = net_of(pad)
            if not name or name not in names:
                continue
            box = pad_world(fp, pad)
            pads.append((names[name], box))
    for nid, (x0, y0, x1, y1, _cx, _cy, layer) in pads:
        layers = range(4) if layer == "*" else (layer_index(layer),)
        for L in layers:
            for iy, ix in grid.cells_in(x0, y0, x1, y1, 0.0):
                if grid.owner[L, iy, ix] in (0, nid):
                    grid.owner[L, iy, ix] = nid
    for nid, (x0, y0, x1, y1, _cx, _cy, layer) in pads:
        layers = range(4) if layer == "*" else (layer_index(layer),)
        cells = []
        for L in layers:
            for iy, ix in grid.cells_in(x0, y0, x1, y1, 0.0):
                cells.append((L, iy, ix))
        # Paint the halo as -nid (exclusive) or SHARED where two nets both claim it.
        for L in layers:
            for iy, ix in grid.cells_in(x0, y0, x1, y1, HALO):
                cur = grid.owner[L, iy, ix]
                if cur == 0:
                    grid.owner[L, iy, ix] = -nid
                elif cur > 0 and cur != nid:
                    pass
                elif cur < 0 and cur != -nid and cur != SHARED:
                    grid.owner[L, iy, ix] = SHARED
        if cells:
            terminals.setdefault(nid, []).append(cells)

    # Existing fanout tracks and vias occupy their nets.
    for item in board.traceItems:
        nid = item.net
        if isinstance(item, Segment):
            L = layer_index(item.layer) if item.layer in LAYERS else 0
            paint_segment(grid, L, item.start.X, item.start.Y, item.end.X, item.end.Y, nid)
        elif isinstance(item, Via):
            paint_via(grid, grid.ix(item.position.X), grid.iy(item.position.Y), nid)

    for zone in board.zones:
        if not isinstance(zone, Zone) or not zone.name.startswith("keepout"):
            continue
        poly = zone.polygons[0].coordinates
        xs = [p.X for p in poly]
        ys = [p.Y for p in poly]
        for iy, ix in grid.cells_in(min(xs), min(ys), max(xs), max(ys), 0.0):
            grid.keep[iy, ix] = 1
    # Stay 0.30 mm inside the rounded outline so copper clears the edge rule.
    # Pad copper that already sits there is left alone so the part can still be reached.
    for iy in range(grid.h):
        for ix in range(grid.w):
            x, y = grid.xy(ix, iy)
            lx, ly = abs(x - 100.0), abs(y - 100.0)
            outside = lx > 21.6 or ly > 21.6 or (lx > 16.6 and ly > 16.6 and (lx - 16.6) ** 2 + (ly - 16.6) ** 2 > 4.7 ** 2)
            if not outside:
                continue
            for L in range(4):
                if int(grid.owner[L, iy, ix]) == 0:
                    grid.owner[L, iy, ix] = SHARED
    # A net with a pad inside a keep-out is the antenna feed and may cross it.
    for nid, groups in terminals.items():
        for cells in groups:
            for _L, iy, ix in cells:
                if grid.keep[iy, ix]:
                    grid.keep_nets.add(nid)
    return terminals


def paint_segment(grid: Grid, L: int, x0, y0, x1, y1, nid: int) -> None:
    n = max(int(math.hypot(x1 - x0, y1 - y0) / (STEP * 0.5)), 1)
    for i in range(n + 1):
        t = i / n
        ix, iy = grid.ix(x0 + (x1 - x0) * t), grid.iy(y0 + (y1 - y0) * t)
        if grid.inside(ix, iy) and grid.owner[L, iy, ix] in (0, nid, -nid):
            grid.owner[L, iy, ix] = nid


def paint_via(grid: Grid, ix: int, iy: int, nid: int) -> None:
    """Claim the via copper plus a one-track clearance ring on every layer."""
    for L in range(4):
        for dy in range(-4, 5):
            for dx in range(-4, 5):
                y, x = iy + dy, ix + dx
                if not grid.inside(x, y):
                    continue
                cur = int(grid.owner[L, y, x])
                if max(abs(dx), abs(dy)) <= 2:
                    if cur in (0, nid, -nid):
                        grid.owner[L, y, x] = nid
                elif cur == 0:
                    grid.owner[L, y, x] = -nid


def via_ok(grid: Grid, iy: int, ix: int, nid: int) -> bool:
    """A through via occupies every copper layer. The drill plus the 0.10 mm
    hole clearance must miss every other net, and the via must stay out of a
    keep-out (antenna feeds are tracks, not vias)."""
    if not grid.inside(ix, iy) or grid.keep[iy, ix]:
        return False
    y0, y1 = max(0, iy - 1), min(grid.h, iy + 2)
    x0, x1 = max(0, ix - 1), min(grid.w, ix + 2)
    for L in grid.allowed:
        window = grid.owner[L, y0:y1, x0:x1]
        if np.any((window != 0) & (window != nid) & (window != -nid)):
            return False
    return True


def enterable(grid: Grid, L, iy, ix, nid: int, loose: bool = False) -> bool:
    if L not in grid.allowed or not grid.inside(ix, iy):
        return False
    if grid.keep[iy, ix] and nid not in grid.keep_nets:
        return False
    cur = int(grid.owner[L, iy, ix])
    if loose:
        # Last-resort pass: other nets' clearance halos are crossable. Their
        # copper (a positive owner) is not.
        return cur <= 0 or cur == nid
    return cur in (0, nid, -nid)


def astar(grid: Grid, start: list[tuple[int, int, int]], reached: np.ndarray, nid: int, lock_layer: int | None, limit: int = 120000, loose: bool = False) -> list[tuple[int, int, int]] | None:
    if any(reached[L, iy, ix] for L, iy, ix in start):
        return []
    hgt, wid = grid.h, grid.w
    parent = np.full(4 * hgt * wid, -1, np.int32)
    seen = np.zeros(4 * hgt * wid, np.uint8)
    def pack(L, iy, ix):
        return (L * hgt + iy) * wid + ix
    pq = []
    via_cache: dict[int, bool] = {}
    for L, iy, ix in start:
        if lock_layer is not None and L != lock_layer:
            continue
        s = pack(L, iy, ix)
        heapq.heappush(pq, (0, 0, s))
        parent[s] = s
    # Goal bias: the nearest already-reached cell, measured on the grid.
    if not reached.any():
        return None
    plane = reached.any(axis=0)
    ys, xs = np.nonzero(plane)
    gy, gx = float(ys.mean()), float(xs.mean())
    expanded = 0
    while pq and expanded < limit:
        _f, g, s = heapq.heappop(pq)
        if seen[s]:
            continue
        seen[s] = 1
        expanded += 1
        L = s // (hgt * wid)
        rem = s % (hgt * wid)
        iy, ix = divmod(rem, wid)
        if reached[L, iy, ix] and not any(s == pack(a, b, c) and False for a, b, c in start):
            # Reached a cell that was connected before this search. The start
            # cells are also marked seen via parent, but they are not in `reached`
            # unless the pad was already connected.
            if not any((L, iy, ix) == st for st in start) or reached[L, iy, ix]:
                if reached[L, iy, ix] and parent[s] != s:
                    path = [(L, iy, ix)]
                    while parent[s] != s:
                        s = int(parent[s])
                        L = s // (hgt * wid)
                        rem = s % (hgt * wid)
                        path.append((L, *divmod(rem, wid)))
                    path.reverse()
                    return path
        moves = [(0, 1, 0, 1), (0, -1, 0, 1), (0, 0, 1, 1), (0, 0, -1, 1)]
        # A through via ties every copper layer at this cell. On the 2-layer flex
        # that is F.Cu straight to B.Cu; stepping one index at a time never gets
        # there, because In2 and In3 are not in the board.
        if lock_layer is None:
            for other in grid.allowed:
                if other != L:
                    moves.append((other - L, 0, 0, 6))
        for dL, dy, dx, cost in moves:
            nL, ny, nx = L + dL, iy + dy, ix + dx
            if lock_layer is not None and nL != lock_layer:
                continue
            if dL != 0:
                key = iy * grid.w + ix
                ok = via_cache.get(key)
                if ok is None:
                    ok = via_ok(grid, iy, ix, nid)
                    via_cache[key] = ok
                if not ok:
                    continue
            elif not enterable(grid, nL, ny, nx, nid, loose):
                continue
            ns = pack(nL, ny, nx)
            if seen[ns] or parent[ns] != -1:
                continue
            parent[ns] = s
            best = abs(gy - ny) + abs(gx - nx)
            heapq.heappush(pq, (g + cost + best, g + cost, ns))
    return None


def mark_path(grid: Grid, reached: np.ndarray, path: list[tuple[int, int, int]], nid: int) -> None:
    for i, (L, iy, ix) in enumerate(path):
        reached[L, iy, ix] = True
        grid.owner[L, iy, ix] = nid
        # Two cells of exclusive halo. A 0.10 mm track then stays at least 0.20 mm
        # from the next copper edge, which clears the 0.10 mm project rule.
        for dy in range(-2, 3):
            for dx in range(-2, 3):
                y, x = iy + dy, ix + dx
                if grid.inside(x, y) and int(grid.owner[L, y, x]) == 0:
                    grid.owner[L, y, x] = -nid
        if i and path[i - 1][0] != L:
            paint_via(grid, ix, iy, nid)
            for layer in range(4):
                reached[layer, iy, ix] = True


def emit(board: Board, grid: Grid, path: list[tuple[int, int, int]], nid: int, width: float) -> None:
    if len(path) < 2:
        return
    code_ok = nid
    run = [path[0]]
    for prev, cur in zip(path, path[1:]):
        if cur[0] != prev[0]:
            _flush(board, grid, run, nid, width)
            x, y = grid.xy(cur[2], cur[1])
            board.traceItems.append(Via(position=Position(x, y), size=0.45, drill=0.2, layers=["F.Cu", "B.Cu"], net=code_ok, tstamp=uid()))
            run = [cur]
        else:
            run.append(cur)
    _flush(board, grid, run, nid, width)


def _flush(board, grid, run, nid, width) -> None:
    if len(run) < 2:
        return
    # Collapse colinear cells into one segment per bend.
    pts = [run[0]]
    for a, b, c in zip(run, run[1:], run[2:]):
        if (b[1] - a[1], b[2] - a[2]) != (c[1] - b[1], c[2] - b[2]):
            pts.append(b)
    pts.append(run[-1])
    L = LAYERS[run[0][0]]
    for a, b in zip(pts, pts[1:]):
        x0, y0 = grid.xy(a[2], a[1])
        x1, y1 = grid.xy(b[2], b[1])
        board.traceItems.append(Segment(start=Position(x0, y0), end=Position(x1, y1), width=width, layer=L, net=nid, tstamp=uid()))


def width_for(name: str) -> float:
    # RF feeds and the switched power rails are drawn first, so they can be
    # wider without threading through a finished maze. 0.20 mm still clears
    # the 0.10 mm rule when the halo below is respected.
    if name.startswith(("LNA", "RF_", "LORA_RF", "LORA_ANT", "GNSS_RF", "GNSS_ANT", "NFC_RF", "NFC_ANT")) or name in {"RF_ANT", "RF_N1"}:
        return 0.2
    if name in {"1V8", "3V3A", "VBAT", "VSYS", "VBUS", "VDD_SPI", "VDDA", "VLED", "VREF", "DISP_3V3", "GNSS_VCC", "GNSS_VIO", "NFC_VDD", "SD_VDD", "MIC_VDD", "GNSS_VBCKP"} or name.startswith("BUCK") or name.startswith("DISP_SW"):
        return 0.2
    return 0.1


def route(board: Board) -> tuple[int, int]:
    names = {n.name: n.number for n in board.nets if n.name and n.name not in POWER}
    # KiCad net numbers are the ids we store. They fit in int16 (a few hundred).
    grid = Grid(board)
    terminals = prepare(board, grid, names)
    order = sorted(names, key=lambda n: (0 if any(k in n for k in ("LNA", "RF_", "USB_", "QSPI", "FLASH", "SPI_", "ANT")) else 1, n))
    done = failed = 0
    for name in order:
        nid = names[name]
        groups = terminals.get(nid) or []
        if len(groups) < 2:
            continue
        reached = np.zeros((4, grid.h, grid.w), np.bool_)
        for L, iy, ix in groups[0]:
            reached[L, iy, ix] = True
        same_layer = {c[0] for g in groups for c in g}
        lock = next(iter(same_layer)) if len(same_layer) == 1 and any(k in name for k in ("LNA", "RF_", "ANT")) else None
        ok = True
        for group in groups[1:]:
            if any(reached[L, iy, ix] for L, iy, ix in group):
                for L, iy, ix in group:
                    reached[L, iy, ix] = True
                continue
            path = astar(grid, group, reached, nid, lock)
            if path is None:
                path = astar(grid, group, reached, nid, None, limit=300000)
            if path is None:
                ok = False
                continue
            mark_path(grid, reached, path, nid)
            emit(board, grid, path, nid, width_for(name))
        if ok:
            done += 1
        else:
            failed += 1
            print(f"unrouted {name}")
    return done, failed


def clean_silk(board: Board) -> int:
    """Hide a reference that would land on another reference or on a pad."""
    boxes = []
    for fp in board.footprints:
        ref = ""
        text = None
        for g in fp.graphicItems:
            if isinstance(g, FpText) and g.type == "reference":
                text = g
                ref = g.text or ""
        if text is None or (text.effects and text.effects.hide):
            continue
        x, y = rot(text.position.X, text.position.Y, fp.position.angle or 0.0)
        x += fp.position.X
        y += fp.position.Y
        w = max(0.8, 0.22 * len(ref))
        boxes.append([x - w / 2, y - 0.2, x + w / 2, y + 0.2, text, fp])
    hidden = 0
    for i, a in enumerate(boxes):
        hit = False
        for b in boxes[i + 1:]:
            if a[2] > b[0] and b[2] > a[0] and a[3] > b[1] and b[3] > a[1]:
                hit = True
                break
        if not hit:
            for pad in a[5].pads:
                _x0, _y0, _x1, _y1, px, py, _layer = pad_world(a[5], pad)
                if abs(px - (a[0] + a[2]) / 2) < 0.6 and abs(py - (a[1] + a[3]) / 2) < 0.4:
                    hit = True
                    break
        if hit and a[4].effects:
            a[4].effects.hide = True
            hidden += 1
    return hidden


def main() -> None:
    pcb = Path(sys.argv[1])
    board = Board.from_file(str(pcb))
    fanout(board)
    done, failed = route(board)
    hidden = clean_silk(board)
    board.to_file(str(pcb))
    from boardgen import hide_reference_silk
    hide_reference_silk(pcb)
    print(f"routed {done} nets, {failed} incomplete, hid {hidden} overlapping refs, {len(board.traceItems)} copper items")


if __name__ == "__main__":
    main()
