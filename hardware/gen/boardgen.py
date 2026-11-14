"""boardgen: seed a KiCad board from a kigen Design and its exported netlist.

Produces <name>.kicad_pcb with: board outline, copper layer set, all nets, every footprint placed per a
floorplan (bottom-side parts flipped), courtyard-only placeholders for parts without a verified
footprint, antenna keep-out zones, and unplaced passives dropped into per-block grids. Routing is
left for the GUI (KiCad 8+/10 for DRC).
"""
from __future__ import annotations

import copy
import json
import math
import re
import os
import subprocess
import uuid as _uuid
from dataclasses import dataclass, field
from pathlib import Path

from kiutils.board import Board
from kiutils.footprint import Footprint, Pad
from kiutils.items.brditems import LayerToken
from kiutils.items.common import Effects, Font, Justify, Net, Position, Stroke
from kiutils.items.fpitems import FpRect, FpText
from kiutils.items.gritems import GrArc, GrLine, GrText
from kiutils.items.zones import FillSettings, Hatch, KeepoutSettings, Zone, ZonePolygon

from kigen import Design, Part, read_netlist

# KiCad's footprint library dir. Defaults to the Linux location; override with KICAD_FOOTPRINT_DIR
# (e.g. macOS: /Applications/KiCad/KiCad.app/Contents/SharedSupport/footprints).
FPDIR = Path(os.environ.get("KICAD_FOOTPRINT_DIR", "/usr/share/kicad/footprints"))
ORIGIN = (100.0, 100.0)          # board frame origin in sheet coordinates (mm)
_LAYER_SWAP = {"F.Cu": "B.Cu", "B.Cu": "F.Cu", "F.Paste": "B.Paste", "B.Paste": "F.Paste", "F.Mask": "B.Mask", "B.Mask": "F.Mask",
               "F.SilkS": "B.SilkS", "B.SilkS": "F.SilkS", "F.CrtYd": "B.CrtYd", "B.CrtYd": "F.CrtYd", "F.Fab": "B.Fab", "B.Fab": "F.Fab",
               "F.Adhes": "B.Adhes", "B.Adhes": "F.Adhes"}
# Courtyard sizes (mm) for parts kept as placeholder footprints. Correct package sizes so layout keep-outs
# are accurate; each should become the real vendor footprint before fab (BHI260AP LGA, MAX86141 WLP-20,
# VEML7700 side-view 4-pin). AXP2101 now uses a real QFN-40 footprint, so it is not listed here.
PLACEHOLDER_SIZES = {"BHI260AP_PLACEHOLDER": (3.6, 4.1), "MAX86141_PLACEHOLDER": (2.05, 1.85),
                     "ALS_PLACEHOLDER": (6.8, 2.35), "SD_NAND": (8.0, 6.0)}


def _uid() -> str:
    return str(_uuid.uuid4())


@dataclass
class Place:
    x: float
    y: float
    rot: float = 0.0
    side: str = "F"          # F = top, B = bottom


@dataclass
class Grid:
    x: float
    y: float
    side: str
    cols: int
    pitch: float = 1.3


@dataclass
class BoardSpec:
    name: str
    size: tuple[float, float]           # outline W x H (mm) in the board frame
    radius: float                        # corner radius
    copper_layers: int
    thickness_mm: float
    places: dict[str, Place]
    grids: dict[str, Grid]               # sheet key -> grid for its unplaced parts
    keepouts: list[tuple[str, float, float, float, float]] = None   # (label, x0, y0, x1, y1) board frame
    notes: list[tuple[str, float, float]] = None                     # (text, x, y)
    # ref -> which outline edge its center must sit near: "x+", "x-", "y+", "y-".
    edge_parts: dict[str, str] = field(default_factory=dict)
    edge_max_mm: float = 4.0
    # Bottom-side rectangle (board frame) that is the battery pocket: parts are shoved out of it.
    pocket: tuple[float, float, float, float] | None = None
    # (net name, layer) copper pours. Antenna keepouts punch these on every copper layer.
    pours: list[tuple[str, str]] = field(default_factory=list)


# ------------------------------------------------------------------------------------------------
def _layer_swap(layer: str) -> str:
    return _LAYER_SWAP.get(layer, layer)


def flip_to_back(fp: Footprint) -> None:
    """Mirror a top-side footprint onto the bottom side the way KiCad does (mirror about the X axis, swap layers)."""
    fp.layer = "B.Cu"
    for pad in fp.pads:
        pad.position.Y = -pad.position.Y
        if pad.position.angle:
            pad.position.angle = -pad.position.angle
        pad.layers = [_layer_swap(l) for l in pad.layers]
    for g in fp.graphicItems:
        if hasattr(g, "layer") and g.layer:
            g.layer = _layer_swap(g.layer)
        for attr in ("start", "end", "mid", "center", "position"):
            p = getattr(g, attr, None)
            if isinstance(p, Position):
                p.Y = -p.Y
                if attr == "position" and p.angle:
                    p.angle = -p.angle
        if hasattr(g, "coordinates"):
            for p in g.coordinates:
                p.Y = -p.Y
        if isinstance(g, FpText):
            g.effects.justify.mirror = True


def load_footprint(lib_id: str) -> Footprint:
    lib, _, name = lib_id.partition(":")
    fp = Footprint.from_file(str(FPDIR / f"{lib}.pretty" / f"{name}.kicad_mod"))
    fp.libraryNickname = lib
    fp.entryName = name
    return fp


def _outline(fp: Footprint, w: float, h: float) -> None:
    fp.graphicItems = [g for g in fp.graphicItems if isinstance(g, FpText)]
    for layer, inset, width in (("F.CrtYd", 0.25, 0.05), ("F.Fab", 0.0, 0.10), ("F.SilkS", 0.12, 0.12)):
        fp.graphicItems.append(FpRect(start=Position(-w / 2 - inset, -h / 2 - inset), end=Position(w / 2 + inset, h / 2 + inset),
                                      layer=layer, width=width, fill="none", tstamp=_uid()))


def _smd(num: str, x: float, y: float, pw: float, ph: float, shape: str = "rect") -> Pad:
    return Pad(number=str(num), type="smd", shape=shape, position=Position(x, y), size=Position(pw, ph),
               layers=["F.Cu", "F.Mask", "F.Paste"])


def _generated(lib_id: str, value: str, w: float, h: float, pads: list[Pad], description: str) -> Footprint:
    fp = Footprint.create_new(library_id=lib_id, value=value, reference="U**")
    nick, _, name = lib_id.partition(":")
    fp.libraryNickname, fp.entryName = nick, name
    _outline(fp, w, h)
    fp.pads = pads
    fp.description = description
    return fp


def max86141_wlp() -> Footprint:
    """WLP-20 land pattern from the MAX86141 pin table. 0.4 mm pitch, body 2.05 x 1.85 mm.

    A1 is the corner at (-x, +y). The datasheet mechanical drawing must confirm that corner
    before fabrication; the electrical ball names match the pin table either way.
    """
    pads = []
    for ri, row in enumerate("ABCD"):
        for col in range(1, 6):
            pads.append(_smd(f"{row}{col}", -0.8 + (col - 1) * 0.4, 0.6 - ri * 0.4, 0.22, 0.22, "circle"))
    return _generated("totem:MAX86141_WLP20", "MAX86141", 2.05, 1.85, pads,
                      "MAX86141 WLP-20. Datasheet top view, bump side down: row A is the top row, A1 (VLED) at the left. 0.4 mm pitch.")


def sd_nand_lga() -> Footprint:
    """8 x 6 mm LGA, eight pads in microSD signal order. Confirm the vendor drawing before fab."""
    xs = [-1.905, -0.635, 0.635, 1.905]
    pads = [_smd(n, x, 2.0, 0.7, 0.9) for n, x in zip((1, 2, 3, 4), xs)]
    pads += [_smd(n, x, -2.0, 0.7, 0.9) for n, x in zip((8, 7, 6, 5), xs)]
    return _generated("totem:SD_NAND_LGA8", "SD-NAND", 8.0, 6.0, pads,
                      "8x6 mm LGA, pads numbered in microSD order; confirm the chosen SD-NAND drawing")


def bhi_lga() -> Footprint:
    """LGA-44 from datasheet Figure 1 (bottom view, pads visible), flipped onto the PCB.

    Pitch is 0.4 mm. Figure 37's dimension callouts are a drawing and did not extract as
    numbers, so these centers are the figure's topology at that pitch. Pad numbers match Table 1.
    Pin 1 is the corner next to pad 28, which lands at the top-left of this top-view footprint.
    """
    # Bottom-view coordinates, Y up, pin 1 at the lower left. Then mirror Y for the top view.
    bv = {}
    pitch = 0.4
    for i, n in enumerate(range(8, 0, -1)):          # left column, top to bottom: 8..1
        bv[n] = (-1.50, 1.40 - i * pitch)
    for i, n in enumerate(range(15, 23)):            # right column, top to bottom: 15..22
        bv[n] = (1.50, 1.40 - i * pitch)
    for i, n in enumerate(range(9, 15)):             # top row, left to right: 9..14
        bv[n] = (-1.00 + i * pitch, 1.80)
    for i, n in enumerate(range(28, 22, -1)):        # bottom row, left to right: 28..23
        bv[n] = (-1.00 + i * pitch, -1.80)
    for i, n in enumerate((34, 35, 36)):
        bv[n] = (-0.40 + i * pitch, 1.00)
    for i, (left, right) in enumerate(((33, 37), (32, 38), (31, 39), (30, 40), (29, 41))):
        y = 0.60 - i * pitch
        bv[left] = (-0.80, y)
        bv[right] = (0.80, y)
    for i, n in enumerate((44, 43, 42)):
        bv[n] = (-0.40 + i * pitch, -1.20)
    pads = [_smd(n, bv[n][0], -bv[n][1], 0.22, 0.22) for n in range(1, 45)]
    return _generated("totem:BHI260AP_LGA44", "BHI260AP", 3.6, 4.1, pads,
                      "BHI260AP LGA-44 from datasheet Figure 1 and Table 1, 0.4 mm pitch")


def veml6035() -> Footprint:
    """VEML6035 OPLGA 2.0 x 2.0 x 0.4 mm. Top view: 1 GND, 2 SDA, 3 INT on one side, 6 VDD, 5 SCL, 4 NC opposite."""
    left = [_smd(n, -0.75, y, 0.35, 0.45) for n, y in ((1, 0.65), (2, 0.0), (3, -0.65))]
    right = [_smd(n, 0.75, y, 0.35, 0.45) for n, y in ((6, 0.65), (5, 0.0), (4, -0.65))]
    return _generated("totem:VEML6035", "VEML6035", 2.0, 2.0, left + right,
                      "VEML6035 datasheet pin order. 0.4 mm tall. Confirm the 0.65 mm pitch against the drawing.")


def bmm350_wlcsp() -> Footprint:
    """3x3 WLCSP, 0.4 mm pitch. Marking-side row A is the top row; A1 is top-left in this top view."""
    rows = {"A": 0.4, "B": 0.0, "C": -0.4}
    cols = {"1": -0.4, "2": 0.0, "3": 0.4}
    names = ["A1", "A2", "A3", "B1", "B2", "B3", "C1", "C2", "C3"]
    pads = []
    for name in names:
        pads.append(Pad(number=name, type="smd", shape="circle", position=Position(cols[name[1]], rows[name[0]]),
                        size=Position(0.22, 0.22), layers=["F.Cu", "F.Mask", "F.Paste"], tstamp=_uid()))
    return _generated("totem:BMM350_WLCSP9", "BMM350", 1.28, 1.28, pads,
                      "BMM350 9-ball map. Confirm the mirror against the mechanical drawing before stuffing.")


def bmp581_lga() -> Footprint:
    """2.0 mm LGA-10 ring. Pin order is the datasheet table; the exact land centers are not from a dimensioned figure."""
    # Left 1-3, bottom 4-5, right 6-8, top 9-10. Y up.
    spots = {
        1: (-0.75, 0.55), 2: (-0.75, 0.0), 3: (-0.75, -0.55),
        4: (-0.30, -0.75), 5: (0.30, -0.75),
        6: (0.75, -0.55), 7: (0.75, 0.0), 8: (0.75, 0.55),
        9: (0.30, 0.75), 10: (-0.30, 0.75),
    }
    pads = [_smd(n, xy[0], xy[1], 0.30, 0.40) for n, xy in spots.items()]
    return _generated("totem:BMP581_LGA10", "BMP581", 2.0, 2.0, pads,
                      "BMP581 pin numbers from the datasheet table. Confirm centers against the land drawing before stuffing.")


GENERATED_FOOTPRINTS = {
    "totem:MAX86141_WLP20": max86141_wlp,
    "totem:SD_NAND_LGA8": sd_nand_lga,
    "totem:BHI260AP_LGA44": bhi_lga,
    "totem:VEML6035": veml6035,
    "totem:BMM350_WLCSP9": bmm350_wlcsp,
    "totem:BMP581_LGA10": bmp581_lga,
}


def placeholder_footprint(name: str, w: float, h: float) -> Footprint:
    fp = Footprint.create_new(library_id=f"totem:{name}_PLACEHOLDER", value=name, reference="U**")
    fp.libraryNickname, fp.entryName = "totem", f"{name}_PLACEHOLDER"
    fp.graphicItems = [g for g in fp.graphicItems if isinstance(g, FpText)]
    for layer, inset in (("F.CrtYd", 0.25), ("F.Fab", 0.0), ("F.SilkS", 0.3)):
        fp.graphicItems.append(FpRect(start=Position(-w / 2 - inset, -h / 2 - inset), end=Position(w / 2 + inset, h / 2 + inset),
                                      layer=layer, width=0.1 if layer != "F.SilkS" else 0.12, fill="none", tstamp=_uid()))
    fp.graphicItems.append(FpText(type="user", text="PLACEHOLDER", position=Position(0, 0, 0), layer="F.Fab",
                                  effects=Effects(font=Font(height=0.5, width=0.5, thickness=0.08)), tstamp=_uid()))
    fp.description = f"courtyard-only placeholder for {name}; replace with the datasheet footprint"
    return fp


def _world_box(fp: Footprint, pl: Place) -> tuple[float, float, float, float]:
    x0, y0, x1, y1 = _bbox(fp)
    a = math.radians(pl.rot or 0.0)
    c, s = math.cos(a), math.sin(a)
    pts = []
    for lx, ly in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
        if pl.side == "B":
            ly = -ly
        rx, ry = lx * c - ly * s, lx * s + ly * c
        pts.append((pl.x + rx, pl.y + ry))
    xs = [p[0] for p in pts]
    ys = [p[1] for p in pts]
    return min(xs), min(ys), max(xs), max(ys)


def _boxes_hit(a, b, gap: float = 0.15) -> bool:
    return not (a[2] + gap <= b[0] or b[2] + gap <= a[0] or a[3] + gap <= b[1] or b[3] + gap <= a[1])


def _set_texts(fp: Footprint, ref: str, value: str, sheet: str, note: str) -> None:
    props = dict(fp.properties or {})
    props["Reference"] = ref
    props["Value"] = value
    props["Sheetname"] = sheet
    if note:
        props["Note"] = note
    fp.properties = props
    for g in fp.graphicItems:
        if isinstance(g, FpText):
            if g.type == "reference":
                g.text = ref
                if g.effects and g.effects.font:
                    g.effects.font.height = 0.35
                    g.effects.font.width = 0.35
                    g.effects.font.thickness = 0.06
                # Passive grids are too tight for a readable refdes. The BOM carries the ref.
                if g.effects and (ref[:1] in "CRL" or ref.startswith(("FB", "TP"))):
                    g.effects.hide = True
            elif g.type == "value":
                g.text = value
                if g.effects:
                    g.effects.hide = True


def _fp_bbox(fp: Footprint) -> tuple[float, float]:
    xs, ys = [0.0], [0.0]
    for pad in fp.pads:
        xs += [pad.position.X - pad.size.X / 2, pad.position.X + pad.size.X / 2]
        ys += [pad.position.Y - pad.size.Y / 2, pad.position.Y + pad.size.Y / 2]
    for g in fp.graphicItems:
        if isinstance(g, FpRect) and g.layer in ("F.CrtYd", "B.CrtYd"):
            xs += [g.start.X, g.end.X]; ys += [g.start.Y, g.end.Y]
    return max(xs) - min(xs), max(ys) - min(ys)


def rounded_rect_outline(board: Board, w: float, h: float, r: float) -> None:
    ox, oy = ORIGIN
    x0, x1, y0, y1 = ox - w / 2, ox + w / 2, oy - h / 2, oy + h / 2
    W = 0.1
    L = lambda a, b: GrLine(start=Position(*a), end=Position(*b), layer="Edge.Cuts", width=W, tstamp=_uid())
    board.graphicItems += [L((x0 + r, y0), (x1 - r, y0)), L((x1, y0 + r), (x1, y1 - r)), L((x1 - r, y1), (x0 + r, y1)), L((x0, y1 - r), (x0, y0 + r))]
    s = math.sqrt(0.5)
    for cx, cy, a, b in [(x1 - r, y0 + r, (x1 - r, y0), (x1, y0 + r)), (x1 - r, y1 - r, (x1, y1 - r), (x1 - r, y1)),
                         (x0 + r, y1 - r, (x0 + r, y1), (x0, y1 - r)), (x0 + r, y0 + r, (x0, y0 + r), (x0 + r, y0))]:
        mx = cx + (a[0] - cx + b[0] - cx) * 0 + (r * s if (a[0] + b[0]) / 2 > cx else -r * s)
        my = cy + (r * s if (a[1] + b[1]) / 2 > cy else -r * s)
        board.graphicItems.append(GrArc(start=Position(*a), mid=Position(mx, my), end=Position(*b), layer="Edge.Cuts", width=W, tstamp=_uid()))


def copper_layers(board: Board, n: int) -> None:
    inner = [LayerToken(ordinal=i, name=f"In{i}.Cu", type="signal") for i in range(1, n - 1)]
    others = [l for l in board.layers if l.name not in ("F.Cu", "B.Cu")]
    board.layers = [LayerToken(0, "F.Cu", "signal")] + inner + [LayerToken(31, "B.Cu", "signal")] + others


def _rect_poly(x0: float, y0: float, x1: float, y1: float) -> ZonePolygon:
    return ZonePolygon(coordinates=[Position(x0, y0), Position(x1, y0), Position(x1, y1), Position(x0, y1)])


def pour(board: Board, net_name: str, net_code: int, layer: str, x0: float, y0: float, x1: float, y1: float) -> None:
    """Solid copper pour. KiCad refills it; antenna keepout zones punch the same copper layers."""
    ox, oy = ORIGIN
    board.zones.append(Zone(
        net=net_code, netName=net_name, layers=[layer], tstamp=_uid(), name=f"pour {net_name} {layer}",
        hatch=Hatch(style="edge", pitch=0.5), priority=0, connectPads=None, clearance=0.3, minThickness=0.2,
        filledAreasThickness="no", keepoutSettings=None,
        fillSettings=FillSettings(yes=True, thermalGap=0.25, thermalBridgeWidth=0.3, islandRemovalMode=0),
        polygons=[_rect_poly(ox + x0, oy + y0, ox + x1, oy + y1)]))


def _bbox(fp: Footprint) -> tuple[float, float, float, float]:
    xs, ys = [0.0], [0.0]
    for pad in fp.pads:
        xs += [pad.position.X - abs(pad.size.X) / 2, pad.position.X + abs(pad.size.X) / 2]
        ys += [pad.position.Y - abs(pad.size.Y) / 2, pad.position.Y + abs(pad.size.Y) / 2]
    for g in fp.graphicItems:
        if isinstance(g, FpRect) and g.layer and "CrtYd" in g.layer:
            xs += [g.start.X, g.end.X]
            ys += [g.start.Y, g.end.Y]
    return min(xs), min(ys), max(xs), max(ys)


def _in_round(x: float, y: float, hw: float, hh: float, r: float) -> bool:
    ax, ay = abs(x), abs(y)
    if ax > hw or ay > hh:
        return False
    if r and ax > hw - r and ay > hh - r:
        return (ax - (hw - r)) ** 2 + (ay - (hh - r)) ** 2 <= r * r + 1e-6
    return True


def _contain(fp: Footprint, pl: Place, spec: BoardSpec) -> Place:
    """Pull a placement inside the rounded outline. Bottom-side parts are mirrored before rotation,
    matching flip_to_back, and the courtyard is not assumed to be centered on the footprint origin."""
    x0, y0, x1, y1 = _bbox(fp)
    a = math.radians(pl.rot or 0.0)
    c, s = math.cos(a), math.sin(a)

    def xf(lx: float, ly: float) -> tuple[float, float]:
        if pl.side == "B":
            ly = -ly
        return lx * c - ly * s, lx * s + ly * c

    local = [xf(lx, ly) for lx, ly in ((x0, y0), (x1, y0), (x1, y1), (x0, y1))]
    xs = [p[0] for p in local]
    ys = [p[1] for p in local]
    hw, hh = spec.size[0] / 2, spec.size[1] / 2
    m = 0.4
    lo_x, hi_x = -hw + m - min(xs), hw - m - max(xs)
    lo_y, hi_y = -hh + m - min(ys), hh - m - max(ys)
    x = pl.x if lo_x > hi_x else min(max(pl.x, lo_x), hi_x)
    y = pl.y if lo_y > hi_y else min(max(pl.y, lo_y), hi_y)
    for _ in range(18):
        if all(_in_round(x + cx, y + cy, hw, hh, spec.radius) for cx, cy in local):
            break
        x *= 0.92
        y *= 0.92
    return Place(x, y, pl.rot, pl.side)


def _shove_out_of_keepouts(pl: Place, keepouts: list, seq: int) -> Place:
    """Non-antenna parts do not sit in an antenna keep-out. The antenna itself is allowed to."""
    for _label, x0, y0, x1, y1 in keepouts:
        if not (x0 < pl.x < x1 and y0 < pl.y < y1):
            continue
        # Step just inside the keep-out's inner edge and walk along it.
        gap = 2.2
        slot = seq % 6
        if (x1 - x0) >= (y1 - y0):
            return Place(x0 + 1.5 + slot * gap, y0 - 2.2, pl.rot, pl.side)
        return Place(x0 - 2.2, y0 + 1.5 + slot * gap, pl.rot, pl.side)
    return pl


def _shove_out_of_pocket(pl: Place, pocket: tuple[float, float, float, float], seq: int) -> Place:
    """Bottom parts whose center falls in the battery pocket are walked out to the nearest rim."""
    x0, y0, x1, y1 = pocket
    if not (x0 < pl.x < x1 and y0 < pl.y < y1):
        return pl
    gap = 2.2
    slot = seq % 8
    dl, dr, db, dt = pl.x - x0, x1 - pl.x, pl.y - y0, y1 - pl.y
    nearest = min(dl, dr, db, dt)
    if nearest == dl:
        return Place(x0 - 2.0, y0 + 1.2 + slot * gap, pl.rot, pl.side)
    if nearest == dr:
        return Place(x1 + 2.0, y0 + 1.2 + slot * gap, pl.rot, pl.side)
    if nearest == db:
        return Place(x0 + 1.2 + slot * gap, y0 - 2.0, pl.rot, pl.side)
    return Place(x0 + 1.2 + slot * gap, y1 + 2.0, pl.rot, pl.side)


def keepout(board: Board, label: str, x0: float, y0: float, x1: float, y1: float, layers: list[str]) -> None:
    ox, oy = ORIGIN
    z = Zone(net=0, netName="", layers=layers, tstamp=_uid(), name=f"keepout {label}", hatch=Hatch(style="edge", pitch=0.5),
             connectPads=None, clearance=0, minThickness=0.25, filledAreasThickness="no",
             # Pads stay allowed so the antenna land pattern can sit in the keep-out. Pours,
             # tracks and vias cannot. Other parts are shoved out before this zone is written.
             # Tracks are allowed so the antenna feed can reach the pad. Vias and
             # pours stay out, and the router still refuses every other net.
             keepoutSettings=KeepoutSettings(tracks="allowed", vias="not_allowed", pads="allowed", copperpour="not_allowed", footprints="allowed"),
             polygons=[ZonePolygon(coordinates=[Position(ox + x0, oy + y0), Position(ox + x1, oy + y0), Position(ox + x1, oy + y1), Position(ox + x0, oy + y1)])])
    board.zones.append(z)


# ------------------------------------------------------------------------------------------------
def build_board(design: Design, netlist_path: Path, spec: BoardSpec, out: Path) -> Path:
    nets = read_netlist(netlist_path)
    node_net = {node: name for name, nodes in nets.items() for node in nodes}
    names = ["", *sorted(nets)]
    code = {n: i for i, n in enumerate(names)}

    board = Board.create_new()
    board.generator = "boardgen"
    board.setup.solderMaskMinWidth = 0.0
    board.setup.packToMaskClearance = 0.0
    board.general.thickness = spec.thickness_mm
    board.titleBlock = None
    copper_layers(board, spec.copper_layers)
    board.nets = [Net(number=i, name=n) for n, i in sorted(code.items(), key=lambda kv: kv[1])]
    rounded_rect_outline(board, spec.size[0], spec.size[1], spec.radius)
    ox, oy = ORIGIN

    grid_cursor: dict[str, int] = {}
    unplaced: list[str] = []
    pocket_seq = 0
    occupied: list[tuple[float, float, float, float]] = []
    # Fixed parts go down first so the passive grids route around the connector courtyards.
    order = {part.ref: i for i, part in enumerate(design.parts)}
    parts = sorted(design.parts, key=lambda p: (0 if p.ref in spec.places else 1, order[p.ref]))
    for part in parts:
        if part.footprint in GENERATED_FOOTPRINTS:
            fp = GENERATED_FOOTPRINTS[part.footprint]()
        elif part.footprint:
            fp = load_footprint(part.footprint)
            # The stock QFN-56 pads are 0.20 mm on a 0.40 mm pitch, so neighboring
            # pads of different nets touch. 0.18 mm leaves a 0.22 mm gap.
            if fp.entryName and "QFN-56" in fp.entryName:
                for pad in fp.pads:
                    if pad.size and min(abs(pad.size.X), abs(pad.size.Y)) <= 0.21:
                        if abs(pad.size.X) <= abs(pad.size.Y):
                            pad.size.X = 0.18 if pad.size.X > 0 else -0.18
                        else:
                            pad.size.Y = 0.18 if pad.size.Y > 0 else -0.18
        else:
            w, h = PLACEHOLDER_SIZES.get(part.custom.name if part.custom else part.name, (3.0, 3.0))
            fp = placeholder_footprint(part.custom.name if part.custom else part.name, w, h)
        _set_texts(fp, part.ref, part.value, part.sheet, part.note)
        fp.tstamp = _uid()
        pl = spec.places.get(part.ref)
        if pl is None:
            g = spec.grids.get(part.sheet)
            if g is None:
                unplaced.append(part.ref)
                pl = Place(0, 0, 0, "F")
            else:
                k = grid_cursor.get(part.sheet, 0)
                grid_cursor[part.sheet] = k + 1
                w, h = _fp_bbox(fp)
                pitch = max(g.pitch, w + 0.4, h + 0.4)
                pl = Place(g.x + (k % g.cols) * pitch, g.y + (k // g.cols) * pitch, 0, g.side)
        # Antenna keep-outs reject parts. The flex PPG window is a copper keep-out
        # that the LEDs and photodiodes are placed in on purpose.
        antenna_keepouts = [k for k in (spec.keepouts or []) if "antenna" in k[0].lower()]
        if antenna_keepouts and not part.ref.startswith("AE"):
            pl = _shove_out_of_keepouts(pl, antenna_keepouts, pocket_seq)
        if spec.pocket and pl.side == "B":
            shoved = _shove_out_of_pocket(pl, spec.pocket, pocket_seq)
            if shoved is not pl:
                pocket_seq += 1
                pl = shoved
        pl = _contain(fp, pl, spec)
        if part.ref not in spec.places:
            hw, hh = spec.size[0] / 2, spec.size[1] / 2
            candidates = [pl]
            y = -hh + 4.0
            while y < hh - 3.5:
                x = -hw + 4.0
                while x < hw - 3.5:
                    candidates.append(Place(x, y, 0, pl.side))
                    x += 1.6
                y += 1.6
            for cand in candidates:
                trial = _contain(fp, cand, spec)
                box = _world_box(fp, trial)
                if any(_boxes_hit(box, o, gap=0.25) for o in occupied):
                    continue
                if antenna_keepouts and not part.ref.startswith("AE"):
                    cx, cy = (box[0] + box[2]) / 2, (box[1] + box[3]) / 2
                    if any(x0 < cx < x1 and y0 < cy < y1 for _n, x0, y0, x1, y1 in antenna_keepouts):
                        continue
                pl = trial
                break
        occupied.append(_world_box(fp, pl))
        if pl.side == "B":
            flip_to_back(fp)
        fp.position = Position(ox + pl.x, oy + pl.y, pl.rot)
        for pad in fp.pads:
            net = node_net.get((part.ref, pad.number))
            if net is not None and not net.startswith("unconnected-"):
                pad.net = Net(number=code[net], name=net)
            else:
                pad.net = None
        board.footprints.append(fp)

    cu_layers = [l.name for l in board.layers if l.name.endswith(".Cu")]
    for label, x0, y0, x1, y1 in (spec.keepouts or []):
        keepout(board, label, x0, y0, x1, y1, cu_layers)
    inset = 2.5
    for net_name, layer in (spec.pours or []):
        if net_name not in code:
            continue
        pour(board, net_name, code[net_name], layer,
             -spec.size[0] / 2 + inset, -spec.size[1] / 2 + inset,
             spec.size[0] / 2 - inset, spec.size[1] / 2 - inset)
    if spec.pocket:
        x0, y0, x1, y1 = spec.pocket
        silk = lambda a, b: GrLine(start=Position(ox + a[0], oy + a[1]), end=Position(ox + b[0], oy + b[1]),
                                   layer="B.SilkS", width=0.15, tstamp=_uid())
        board.graphicItems += [silk((x0, y0), (x1, y0)), silk((x1, y0), (x1, y1)), silk((x1, y1), (x0, y1)), silk((x0, y1), (x0, y0))]
        board.graphicItems.append(GrText(text="BATTERY POCKET", knockout=False, position=Position(ox + (x0 + x1) / 2, oy + (y0 + y1) / 2, 0),
                                         layer="B.SilkS", effects=Effects(font=Font(height=1.2, width=1.2, thickness=0.18), justify=Justify()), tstamp=_uid()))
    for text, x, y in (spec.notes or []):
        board.graphicItems.append(GrText(text=text, knockout=False, position=Position(ox + x, oy + y, 0), layer="Cmts.User",
                                         effects=Effects(font=Font(height=0.8, width=0.8, thickness=0.12), justify=Justify()), tstamp=_uid()))
    board.graphicItems.append(GrText(text=f"{design.title} rev {design.rev}", knockout=False, position=Position(ox, oy - spec.size[1] / 2 - 2.5, 0),
                                     layer="F.SilkS", effects=Effects(font=Font(height=1.0, width=1.0, thickness=0.15), justify=Justify()), tstamp=_uid()))
    out.parent.mkdir(parents=True, exist_ok=True)
    board.to_file(str(out))
    hide_reference_silk(out)
    rules = {
        "origin": list(ORIGIN),
        "size": list(spec.size),
        "radius": spec.radius,
        "edge_parts": spec.edge_parts or {},
        "edge_max_mm": spec.edge_max_mm,
        "antenna_keepouts": [label for label, *_ in (spec.keepouts or []) if "antenna" in label.lower()],
    }
    out.with_suffix(".boardcheck.json").write_text(json.dumps(rules, indent=2) + "\n")
    if unplaced:
        print(f"  unplaced (no place, no grid): {unplaced}")
    return out


def export_board_pdf(board_path: Path, layers: str = "F.Cu,B.Cu,Edge.Cuts,F.SilkS,B.SilkS,F.CrtYd,B.CrtYd,Cmts.User") -> Path:
    out = board_path.with_suffix(".layout.pdf")
    subprocess.run(["kicad-cli", "pcb", "export", "pdf", "--layers", layers, "-o", str(out), str(board_path)], check=True, capture_output=True, text=True)
    return out


def hide_reference_silk(board_path: Path) -> None:
    """KiCad 9 stores the reference as a property. kiutils writes that property
    without a position, so every refdes piles up on the part. Hide them. The
    BOM still carries the reference. Buttons, connectors, antennas and the
    battery stay visible because they sit on the edge."""
    text = Path(board_path).read_text()
    keep = ("SW", "J", "AE", "BT")

    def repl(match: re.Match) -> str:
        ref = match.group(1)
        if ref.startswith(keep):
            return (
                f'(property "Reference" "{ref}" (at 0 -1.6 0) (layer "F.SilkS") '
                f'(effects (font (size 0.4 0.4) (thickness 0.08))))'
            )
        return (
            f'(property "Reference" "{ref}" (hide yes) (at 0 0 0) (layer "F.SilkS") '
            f'(effects (font (size 0.3 0.3) (thickness 0.06))))'
        )

    text = re.sub(r'\(property "Reference" "([^"]+)"\)', repl, text)
    Path(board_path).write_text(text)


def export_board_svg(board_path: Path, layers: str) -> Path:
    out = board_path.with_suffix(".svg")
    subprocess.run(["kicad-cli", "pcb", "export", "svg", "--layers", layers, "--page-size-mode", "2", "-o", str(out), str(board_path)], check=True, capture_output=True, text=True)
    return out


# ------------------------------------------------------------------------------------------------
# Floorplans. Board frame: x runs 12 o'clock (-) -> 6 o'clock (+), y runs 9 o'clock (-) -> 3 o'clock (+).
# ------------------------------------------------------------------------------------------------
def _main_spec() -> BoardSpec:
    """44 mm square floorplan. Edge parts and antenna keepouts are derived from the outline,
    so a later size change moves them with the edge instead of leaving them at the old tonneau rim.

    Board frame: x is 12 o'clock (negative) to 6 o'clock (positive), y is 9 o'clock (negative)
    to 3 o'clock (positive). The bottom center is a battery pocket; tall parts live in the rim
    and the top side stays low (bare QFN, WSON flash, chip antenna).
    """
    w, h = 44.0, 44.0
    hx, hy = w / 2.0, h / 2.0
    edge = 2.6
    ye, xe = hy - edge, hx - edge
    return BoardSpec(
        name="totem-main", size=(w, h), radius=5.0, copper_layers=6, thickness_mm=0.8,
        places={
            # Top. U1 rotation 270 turns footprint -X (LNA_IN, pad 1) toward +Y, the 3 o'clock edge.
            "U1": Place(0.0, 3.2, 270, "F"),
            "U16": Place(9.4, 3.2, 0, "F"),
            "Y4": Place(-8.4, 1.2, 0, "F"),
            "U14": Place(10.0, -6.0, 0, "F"),
            "C201": Place(0.0, 9.0, 0, "F"),
            "L201": Place(0.0, 12.0, 0, "F"),
            "C202": Place(4.5, 14.0, 0, "F"),
            "AE4": Place(0.0, hy - 1.8, 0, "F"),
            "U3": Place(-8.0, -ye, 0, "F"),
            "U6": Place(-12.5, -2.0, 0, "F"),
            "AE2": Place(-hx + 1.8, -8.0, 0, "F"),
            "U13": Place(-xe, 8.0, 90, "F"),
            "U2": Place(14.0, -12.0, 0, "F"),
            "SW1": Place(-14.0, ye, 90, "F"),
            "SW2": Place(14.0, ye, 90, "F"),
            "SW3": Place(15.5, -ye, 90, "F"),
            # Bottom rim, outside the battery pocket.
            "U4": Place(16.5, -3.0, 0, "B"),
            "Y1": Place(16.5, -8.0, 0, "B"),
            "U5": Place(16.5, 4.5, 0, "B"),
            "AE1": Place(hx - 1.8, 5.5, 90, "B"),
            "U8": Place(-16.4, 14.6, 0, "B"),
            "BT1": Place(-16.4, 8.0, 0, "B"),
            "Y3": Place(-16.4, -4.0, 0, "B"),
            "U9": Place(16.4, 15.2, 0, "B"),
            "U10": Place(16.4, 11.4, 0, "B"),
            "M1": Place(19.4, 8.0, 0, "B"),
            "U11": Place(-16.4, -15.2, 0, "B"),
            "U12": Place(-16.4, 5.0, 0, "B"),
            "U7": Place(15.5, -6.0, 0, "B"),
            "Y2": Place(16.5, -12.0, 0, "B"),
            "AE3": Place(14.5, -18.4, 0, "B"),
            "J1": Place(0.0, -hy + 4.5, 0, "B"),
            "J2": Place(14.0, 0.0, 90, "B"),
            **{f"TP{i}": Place(-18.8, -1.5 + (i - 1) * 0.9, 0, "B") for i in range(1, 11)},
        },
        grids={
            "mcu": Grid(-6.0, -10.0, "F", 8, 2.0),
            "gnss": Grid(-8.0, -16.0, "F", 4, 2.0),
            "conn": Grid(8.0, -8.0, "F", 4, 2.0),
            "lora": Grid(8.0, 15.5, "B", 4, 2.2),
            "nfc": Grid(-2.0, -18.2, "B", 4, 2.2),
            "power": Grid(-10.0, -18.0, "B", 5, 2.2),
            "periph": Grid(4.0, 16.5, "B", 4, 2.2),
        },
        keepouts=[
            ("LoRa antenna", hx - 6.0, 1.0, hx, 10.0),
            ("GNSS antenna", -hx, -12.0, -hx + 6.5, -3.0),
            ("Wi-Fi antenna", -8.0, hy - 7.0, 8.0, hy),
        ],
        notes=[
            ("12 o'clock  GNSS", -hx + 10.0, 1.5),
            ("6 o'clock  LoRa", hx - 10.0, -12.0),
            ("3 o'clock  Wi-Fi", -6.0, hy - 4.5),
            ("9 o'clock  mic / display", 2.0, -hy + 5.5),
        ],
        edge_parts={
            "SW1": "y+", "SW2": "y+", "SW3": "y-", "U3": "y-", "J1": "y-",
            "AE4": "y+", "AE1": "x+", "AE2": "x-", "U13": "x-",
        },
        edge_max_mm=6.0,
        pocket=(-13.0, -10.0, 13.0, 10.0),
        pours=[("GND", "In1.Cu"), ("3V3", "In4.Cu")],
    )


MAIN_SPEC = _main_spec()

FLEX_SPEC = BoardSpec(
    name="totem-sensor-flex", size=(30.0, 24.0), radius=8.0, copper_layers=2, thickness_mm=0.2,
    places={
        # F = skin side: PPG optics (3 LEDs + 2 photodiodes), skin temperature (Rev C: no electrodes/heat-flux)
        "D1": Place(3.0, -2.5, 0, "F"), "D2": Place(7.0, -2.5, 0, "F"), "D3": Place(5.0, 2.5, 0, "F"),
        "PD1": Place(5.0, -5.5, 0, "F"), "PD2": Place(5.0, 5.5, 0, "F"),
        "U2": Place(-5.0, 0.0, 0, "F"),
        # B = inside: connector, MAX86141 AFE, ambient temperature
        "J1": Place(-6.0, -7.3, 90, "B"), "U1": Place(-6.0, 0.0, 0, "B"), "U3": Place(-6.0, 6.5, 0, "B"),
    },
    grids={"flex": Grid(6.0, -9.5, "B", 5)},
    keepouts=[("PPG window (no copper)", 2.0, -4.0, 8.0, 4.0)],
    notes=[("skin side = F", -13.0, -11.0)],
)
