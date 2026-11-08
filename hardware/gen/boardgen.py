"""boardgen: seed a KiCad board from a kigen Design and its exported netlist.

Produces <name>.kicad_pcb with: board outline, copper layer set, all nets, every footprint placed per a
floorplan (bottom-side parts flipped), courtyard-only placeholders for parts without a verified
footprint, antenna keep-out zones, and unplaced passives dropped into per-block grids. Routing is
left for the GUI (KiCad 8+/10 for DRC).
"""
from __future__ import annotations

import copy
import math
import re
import os
import subprocess
import uuid as _uuid
from dataclasses import dataclass
from pathlib import Path

from kiutils.board import Board
from kiutils.footprint import Footprint
from kiutils.items.brditems import LayerToken
from kiutils.items.common import Effects, Font, Justify, Net, Position, Stroke
from kiutils.items.fpitems import FpRect, FpText
from kiutils.items.gritems import GrArc, GrLine, GrText
from kiutils.items.zones import Hatch, KeepoutSettings, Zone, ZonePolygon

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


def _set_texts(fp: Footprint, ref: str, value: str) -> None:
    for g in fp.graphicItems:
        if isinstance(g, FpText):
            if g.type == "reference":
                g.text = ref
            elif g.type == "value":
                g.text = value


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


def keepout(board: Board, label: str, x0: float, y0: float, x1: float, y1: float, layers: list[str]) -> None:
    ox, oy = ORIGIN
    z = Zone(net=0, netName="", layers=layers, tstamp=_uid(), name=f"keepout {label}", hatch=Hatch(style="edge", pitch=0.5),
             connectPads=None, clearance=0, minThickness=0.25, filledAreasThickness="no",
             keepoutSettings=KeepoutSettings(tracks="not_allowed", vias="not_allowed", pads="not_allowed", copperpour="not_allowed", footprints="allowed"),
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
    board.general.thickness = spec.thickness_mm
    board.titleBlock = None
    copper_layers(board, spec.copper_layers)
    board.nets = [Net(number=i, name=n) for n, i in sorted(code.items(), key=lambda kv: kv[1])]
    rounded_rect_outline(board, spec.size[0], spec.size[1], spec.radius)
    ox, oy = ORIGIN

    grid_cursor: dict[str, int] = {}
    unplaced: list[str] = []
    for part in design.parts:
        if part.footprint:
            fp = load_footprint(part.footprint)
        else:
            w, h = PLACEHOLDER_SIZES.get(part.custom.name if part.custom else part.name, (3.0, 3.0))
            fp = placeholder_footprint(part.custom.name if part.custom else part.name, w, h)
        _set_texts(fp, part.ref, part.value)
        fp.tstamp = _uid()
        fp.properties = {"Sheetname": part.sheet, "Note": part.note} if part.note else {"Sheetname": part.sheet}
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

    for label, x0, y0, x1, y1 in (spec.keepouts or []):
        keepout(board, label, x0, y0, x1, y1, [l.name for l in board.layers if l.name.endswith(".Cu")])
    for text, x, y in (spec.notes or []):
        board.graphicItems.append(GrText(text=text, knockout=False, position=Position(ox + x, oy + y, 0), layer="Cmts.User",
                                         effects=Effects(font=Font(height=0.8, width=0.8, thickness=0.12), justify=Justify()), tstamp=_uid()))
    board.graphicItems.append(GrText(text=f"{design.title} rev {design.rev}", knockout=False, position=Position(ox, oy - spec.size[1] / 2 - 2.5, 0),
                                     layer="F.SilkS", effects=Effects(font=Font(height=1.0, width=1.0, thickness=0.15), justify=Justify()), tstamp=_uid()))
    out.parent.mkdir(parents=True, exist_ok=True)
    board.to_file(str(out))
    if unplaced:
        print(f"  unplaced (no place, no grid): {unplaced}")
    return out


def export_board_pdf(board_path: Path, layers: str = "F.Cu,B.Cu,Edge.Cuts,F.SilkS,B.SilkS,F.CrtYd,B.CrtYd,Cmts.User") -> Path:
    out = board_path.with_suffix(".layout.pdf")
    subprocess.run(["kicad-cli", "pcb", "export", "pdf", "--layers", layers, "-o", str(out), str(board_path)], check=True, capture_output=True, text=True)
    return out


def export_board_svg(board_path: Path, layers: str) -> Path:
    out = board_path.with_suffix(".svg")
    subprocess.run(["kicad-cli", "pcb", "export", "svg", "--layers", layers, "--page-size-mode", "2", "-o", str(out), str(board_path)], check=True, capture_output=True, text=True)
    return out


# ------------------------------------------------------------------------------------------------
# Floorplans. Board frame: x runs 12 o'clock (-) -> 6 o'clock (+), y runs 9 o'clock (-) -> 3 o'clock (+).
# ------------------------------------------------------------------------------------------------
MAIN_SPEC = BoardSpec(
    # Rev C: SQUARE outline (was 44x32 tonneau) for the 2.16" 480x480 square panel + square case.
    # 44x44 is a PLACEHOLDER [MEASURE] -- width kept so the tuned placements/antenna keepouts stay inside;
    # set the real square size from the panel 2D drawing + case calipers before fab.
    name="totem-main", size=(44.0, 44.0), radius=5.0, copper_layers=6, thickness_mm=0.8,
    places={
        # top side: compute, GNSS, mic, display connector, pushers
        "U1": Place(6.0, 7.0, 90, "F"),          # ESP32-S3 module; rotate so the antenna end faces the 3 o'clock edge
        "U6": Place(-14.0, 4.0, 0, "F"),         # MAX-M10S
        "AE2": Place(-18.6, -8.0, 0, "F"),       # GNSS chip antenna, 12 o'clock edge
        "U3": Place(0.0, -13.6, 0, "F"),         # PDM mic at the 9 o'clock edge (acoustic port)
        "J1": Place(-7.0, -12.5, 0, "F"),        # display FPC
        "U13": Place(12.0, -6.0, 0, "F"),        # ambient-light sensor (front, under a clear bezel window)
        "SW1": Place(-12.0, 13.8, 90, "F"), "SW3": Place(0.0, 13.8, 90, "F"), "SW2": Place(12.0, 13.8, 90, "F"),
        # bottom side: radios, power, storage, haptics, flex connector
        "U4": Place(15.0, 4.0, 0, "B"), "Y1": Place(15.0, -2.5, 0, "B"), "U5": Place(18.5, 8.0, 0, "B"),
        "AE1": Place(19.8, -4.0, 90, "B"),       # LoRa chip antenna, 6 o'clock edge
        "U7": Place(-6.0, 2.0, 0, "B"), "Y2": Place(-6.0, -3.5, 0, "B"), "AE3": Place(-6.0, 7.0, 0, "B"),
        "U8": Place(6.0, -9.0, 0, "B"), "U12": Place(-1.0, -9.0, 0, "B"),
        "U11": Place(-15.0, -8.0, 0, "B"), "U9": Place(-16.0, 10.0, 0, "B"), "Y3": Place(-16.0, 6.0, 0, "B"),
        "U10": Place(10.0, 10.0, 0, "B"), "M1": Place(14.0, 13.0, 0, "B"),
        "J2": Place(0.0, 9.0, 0, "B"), "BT1": Place(-10.0, 13.5, 0, "B"),
        **{f"TP{i}": Place(2.0 * i, 14.5, 0, "B") for i in range(1, 11)},
    },
    grids={"mcu": Grid(-2.0, -6.0, "F", 8), "gnss": Grid(-20.0, 10.0, "F", 4), "conn": Grid(-20.0, -4.0, "F", 4),
           "lora": Grid(10.0, -14.0, "B", 6), "nfc": Grid(-20.0, -4.0, "B", 5), "power": Grid(-2.0, -15.0, "B", 8), "periph": Grid(-21.0, 1.0, "B", 3)},
    keepouts=[("LoRa antenna", 17.5, -8.0, 22.0, 0.0), ("GNSS antenna", -22.0, -12.0, -15.5, -4.0), ("module antenna end", 2.0, 14.0, 14.0, 16.0)],
    notes=[("12 o'clock", -21.0, -15.0), ("6 o'clock", 19.0, -15.0), ("3 o'clock edge: pushers", 0.0, 17.5), ("9 o'clock edge: display FPC, mic port", 0.0, -17.5)],
)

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
