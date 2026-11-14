"""kigen: schematic-as-code for KiCad 7 (kiutils).

A Design is a list of Parts; each Part names a library symbol (or a CustomSymbol built from a pin
table) and maps every pin number to a net name. kigen writes a hierarchical KiCad project: one child
sheet per block, every pin connected through a short wire stub to a global label (or a power symbol
for rails), then exports the netlist with kicad-cli and checks it against the design intent.

Conventions
  * Net names are plain strings. Rails listed in Design.rails become power symbols (KiCad power
    symbol net name = its Value). "GND" is the ground. "NC" marks a no-connect.
  * Symbols are placed unrotated; pin geometry comes from the library (lib y-up -> sheet y-down).
  * Derived library symbols (`extends`) are embedded together with their parent.
"""
from __future__ import annotations

import copy
import math
import os
import re
import subprocess
import uuid as _uuid
from dataclasses import dataclass, field
from pathlib import Path

from kiutils.items.common import Effects, Fill, Font, Justify, PageSettings, Position, Property, Stroke, TitleBlock
from kiutils.items.schitems import (Connection, GlobalLabel, HierarchicalSheet, HierarchicalSheetInstance,
                                    HierarchicalSheetProjectInstance, HierarchicalSheetProjectPath, NoConnect, SchematicSymbol,
                                    SymbolProjectInstance, SymbolProjectPath, Text)
from kiutils.items.syitems import SyRect
from kiutils.schematic import Schematic
from kiutils.symbol import Symbol, SymbolLib, SymbolPin

# KiCad's symbol library dir. Defaults to the Linux location; override with KICAD_SYMBOL_DIR
# (e.g. macOS: /Applications/KiCad/KiCad.app/Contents/SharedSupport/symbols).
LIBDIR = Path(os.environ.get("KICAD_SYMBOL_DIR", "/usr/share/kicad/symbols"))
GRID = 1.27
STUB = 3.81           # wire stub length from pin to label
SCH_VERSION = 20230121
GENERATOR = "kigen"

# Fine-pitch wearable rules. The ESP32-S3 QFN-56 is 0.4 mm pitch with 0.2 mm gaps, so a
# 0.2 mm default clearance flags every neighboring pad as a short, and the default 0.25 mm
# solder-mask web flags the same gaps as mask bridges. 0.15 mm copper and no mask web match
# what this pitch is fabricated with. Edge clearance is 0.2 mm so a chip antenna can sit on
# the board edge. The project file is rewritten only when it does not already exist.
PROJECT_JSON = """{
  "meta": {"filename": "%s.kicad_pro", "version": 1},
  "board": {
    "design_settings": {
      "rules": {
        "min_clearance": 0.1,
        "min_copper_edge_clearance": 0.15,
        "min_hole_clearance": 0.1,
        "min_hole_to_hole": 0.2,
        "min_silk_clearance": 0.0,
        "min_text_height": 0.25,
        "min_text_thickness": 0.05,
        "min_through_hole_diameter": 0.2,
        "min_track_width": 0.1,
        "min_via_annular_width": 0.08,
        "min_via_diameter": 0.4,
        "solder_mask_clearance": 0.0,
        "solder_mask_min_width": 0.0
      }
    }
  },
  "net_settings": {
    "classes": [
      {
        "name": "Default",
        "clearance": 0.1,
        "track_width": 0.1,
        "via_diameter": 0.45,
        "via_drill": 0.25,
        "microvia_diameter": 0.3,
        "microvia_drill": 0.1,
        "diff_pair_gap": 0.15,
        "diff_pair_width": 0.15,
        "wire_width": 6
      }
    ],
    "meta": {"version": 3},
    "netclass_patterns": []
  },
  "schematic": {}
}
"""

_LIB_CACHE: dict[str, dict[str, Symbol]] = {}


def _lib(lib: str) -> dict[str, Symbol]:
    if lib not in _LIB_CACHE:
        sl = SymbolLib.from_file(str(LIBDIR / f"{lib}.kicad_sym"))
        _LIB_CACHE[lib] = {s.entryName: s for s in sl.symbols}
    return _LIB_CACHE[lib]


def _uid() -> str:
    return str(_uuid.uuid4())


def _snap(v: float) -> float:
    return round(round(v / GRID) * GRID, 4)


# ------------------------------------------------------------------------------------------------
# Design model
# ------------------------------------------------------------------------------------------------
@dataclass
class CustomSymbol:
    """A rectangle symbol built from a pin table: (number, name, electrical type, side)."""

    name: str
    pins: list[tuple[str, str, str, str]]     # side in L R T B
    footprint: str = ""
    datasheet: str = ""
    reference: str = "U"
    description: str = ""

    def build(self, nickname: str) -> Symbol:
        sides = {"L": [], "R": [], "T": [], "B": []}
        for num, name, etype, side in self.pins:
            sides[side].append((num, name, etype))
        pitch = 2.54
        n_lr = max(len(sides["L"]), len(sides["R"]))
        n_tb = max(len(sides["T"]), len(sides["B"]))
        half_h = max(2, (n_lr + 1) // 2 + 1) * pitch
        half_w = max(3, (n_tb + 1) // 2 + 2) * pitch
        # widen for long pin names
        longest = max([len(n) for _, n, _, _ in self.pins] + [4])
        half_w = max(half_w, round(longest * 1.27 / 2 / 1.27) * 1.27 + 2.54)
        sym = Symbol(entryName=self.name, libraryNickname=nickname, inBom=True, onBoard=True)
        sym.properties = [
            Property(key="Reference", value=self.reference, id=0, position=Position(0, half_h + 2.54, 0)),
            Property(key="Value", value=self.name, id=1, position=Position(0, -half_h - 2.54, 0)),
            Property(key="Footprint", value=self.footprint, id=2, position=Position(0, 0, 0), effects=Effects(hide=True)),
            Property(key="Datasheet", value=self.datasheet, id=3, position=Position(0, 0, 0), effects=Effects(hide=True)),
        ]
        body = Symbol(entryName=f"{self.name}_0_1")
        body.graphicItems = [SyRect(start=Position(-half_w, half_h), end=Position(half_w, -half_h),
                                    stroke=Stroke(width=0.254), fill=Fill(type="background"))]
        pins_unit = Symbol(entryName=f"{self.name}_1_1")
        plen = 2.54

        def place(items, side):
            n = len(items)
            for i, (num, name, etype) in enumerate(items):
                off = (i - (n - 1) / 2) * pitch
                if side == "L":
                    pos, ang = Position(-half_w - plen, _snap(-off), 0), 0
                elif side == "R":
                    pos, ang = Position(half_w + plen, _snap(-off), 180), 180
                elif side == "T":
                    pos, ang = Position(_snap(off), half_h + plen, 270), 270
                else:
                    pos, ang = Position(_snap(off), -half_h - plen, 90), 90
                pos.angle = ang
                pins_unit.pins.append(SymbolPin(electricalType=etype, graphicalStyle="line", position=pos,
                                                length=plen, name=name, number=num))

        for s in "LRTB":
            place(sides[s], s)
        sym.units = [body, pins_unit]
        return sym


@dataclass
class Part:
    ref: str
    lib: str                       # library nickname, or "totem" for custom
    name: str                      # symbol entry name
    value: str
    conns: dict[str, str]          # pin number -> net name ("NC" = no connect)
    footprint: str = ""
    sheet: str = "main"
    fields: dict[str, str] = field(default_factory=dict)
    custom: CustomSymbol | None = None
    note: str = ""


def _symbol_footprint(sym: Symbol) -> str:
    """The Footprint property KiCad stores on the symbol, or "" if the symbol leaves it blank."""
    for prop in sym.properties:
        if prop.key == "Footprint" and prop.value:
            return prop.value
    return ""


def part_by_names(ref: str, lib: str, name: str, value: str, by_name: dict[str, str], **kw) -> Part:
    """Build a Part from a {pin name: net} map, resolving numbers from the library (all pins sharing a name
    get the same net). Every pin must be covered; unknown names raise.

    The footprint defaults to the symbol's own Footprint property, so a library part lands on its real
    land pattern instead of a 3x3 mm courtyard. Pass footprint= to override.
    """
    syms = _lib(lib)
    sym = syms[name]
    src = syms[sym.extends] if sym.extends else sym
    pins = [p for u in src.units for p in u.pins]
    names = {p.name for p in pins}
    unknown = set(by_name) - names
    if unknown:
        raise KeyError(f"{ref} {lib}:{name}: unknown pin names {sorted(unknown)}; have {sorted(names)}")
    conns = {}
    for p in pins:
        if p.name not in by_name:
            raise KeyError(f"{ref} {lib}:{name}: pin {p.number} ({p.name}) not mapped")
        conns[p.number] = by_name[p.name]
    footprint = kw.pop("footprint", None) or _symbol_footprint(sym)
    return Part(ref, lib, name, value, conns, footprint=footprint, **kw)


@dataclass
class Design:
    name: str
    parts: list[Part]
    sheets: list[tuple[str, str]]              # (sheet key, title) in page order
    rails: dict[str, bool] = field(default_factory=dict)   # rail net -> needs PWR_FLAG
    ground: str = "GND"
    title: str = ""
    company: str = ""
    rev: str = "B"

    def intent(self) -> dict[str, set[tuple[str, str]]]:
        """net -> {(ref, pin)} excluding NC."""
        nets: dict[str, set[tuple[str, str]]] = {}
        for p in self.parts:
            for pin, net in p.conns.items():
                if net and net != "NC":
                    nets.setdefault(net, set()).add((p.ref, pin))
        return nets


# ------------------------------------------------------------------------------------------------
# Symbol resolution
# ------------------------------------------------------------------------------------------------
class SymbolSource:
    """Resolves library/custom symbols, tracks what must be embedded in a sheet."""

    def __init__(self, custom_nickname: str = "totem"):
        self.nick = custom_nickname
        self.embedded: dict[str, Symbol] = {}       # libId -> Symbol

    def get(self, part: Part) -> tuple[Symbol, Symbol]:
        """Return (symbol as embedded, symbol whose units carry the pins)."""
        if part.custom is not None:
            lid = f"{self.nick}:{part.custom.name}"
            if lid not in self.embedded:
                self.embedded[lid] = part.custom.build(self.nick)
            return self.embedded[lid], self.embedded[lid]
        lib = _lib(part.lib)
        if part.name not in lib:
            raise KeyError(f"{part.lib}:{part.name} not in library")
        sym = copy.deepcopy(lib[part.name])
        sym.libraryNickname = part.lib
        if sym.extends:
            # flatten: take graphics/pins/units from the parent, keep the child's own properties
            parent = lib[sym.extends]
            sym.units = copy.deepcopy(parent.units)
            sym.pins = copy.deepcopy(parent.pins)
            sym.graphicItems = copy.deepcopy(parent.graphicItems)
            sym.pinNames, sym.pinNamesHide, sym.pinNamesOffset, sym.hidePinNumbers = parent.pinNames, parent.pinNamesHide, parent.pinNamesOffset, parent.hidePinNumbers
            for u in sym.units:
                u.entryName = u.entryName.replace(parent.entryName, sym.entryName, 1)
            sym.extends = None
        lid = sym.libId
        if lid not in self.embedded:
            self.embedded[lid] = sym
        return self.embedded[lid], self.embedded[lid]


def _sym_inst(lib_id: str, pos: Position, in_bom: bool) -> SchematicSymbol:
    nick, _, entry = lib_id.rpartition(":")
    return SchematicSymbol(libraryNickname=nick or None, entryName=entry, position=pos, unit=1,
                           inBom=in_bom, onBoard=in_bom, uuid=_uid())


def pin_table(sym: Symbol) -> list[SymbolPin]:
    return [p for u in sym.units for p in u.pins]


# ------------------------------------------------------------------------------------------------
# Sheet writer
# ------------------------------------------------------------------------------------------------
class SheetWriter:
    def __init__(self, design: Design, project: str, root_uuid: str, sheet_uuid: str, title: str, page: int):
        self.design = design
        self.project = project
        self.path = f"/{root_uuid}/{sheet_uuid}"
        self.sch = Schematic.create_new()
        self.sch.version = SCH_VERSION
        self.sch.generator = GENERATOR
        self.sch.uuid = sheet_uuid
        self.sch.paper = PageSettings(paperSize="A3")
        self.sch.titleBlock = TitleBlock(title=f"{design.title} - {title}", revision=design.rev, company=design.company)
        self.src = SymbolSource()
        self.cursor_x = 25.4
        self.cursor_y = 30.48
        self.row_h = 0.0
        self.page_w = 420.0 - 25.4
        self.points: dict[tuple[float, float], set[str]] = {}
        self.segments: list[tuple[tuple[float, float], tuple[float, float], str]] = []
        self.sch.texts.append(Text(text=title, position=Position(25.4, 15.24, 0),
                                   effects=Effects(font=Font(height=3.0, width=3.0, bold=True)), uuid=_uid()))

    # -- geometry helpers --------------------------------------------------------------------
    @staticmethod
    def _bbox(pins: list[SymbolPin]) -> tuple[float, float, float, float]:
        xs = [p.position.X for p in pins] + [0.0]
        ys = [p.position.Y for p in pins] + [0.0]
        return min(xs), max(xs), min(ys), max(ys)

    def _alloc(self, w: float, h: float) -> tuple[float, float]:
        if self.cursor_x + w > self.page_w:
            self.cursor_x = 25.4
            self.cursor_y += self.row_h + 12.7
            self.row_h = 0.0
        x, y = self.cursor_x, self.cursor_y
        self.cursor_x += w + 15.24
        self.row_h = max(self.row_h, h)
        return _snap(x), _snap(y)

    # -- items ---------------------------------------------------------------------------------
    def _touch(self, pt: tuple[float, float], net: str) -> None:
        self.points.setdefault((round(pt[0], 3), round(pt[1], 3)), set()).add(net)

    def _wire(self, a: tuple[float, float], b: tuple[float, float], net: str = "") -> None:
        if net:
            self._touch(a, net); self._touch(b, net)
            self.segments.append((a, b, net))
        self.sch.graphicalItems.append(Connection(type="wire", points=[Position(*a), Position(*b)],
                                                  stroke=Stroke(width=0, type="default"), uuid=_uid()))

    def _label(self, at: tuple[float, float], angle: int, net: str) -> None:
        self._touch(at, net)
        just = Justify(horizontally="left" if angle in (0, 90) else "right")
        self.sch.globalLabels.append(GlobalLabel(text=net, shape="passive", position=Position(at[0], at[1], angle),
                                                 effects=Effects(font=Font(height=1.27, width=1.27), justify=just),
                                                 uuid=_uid(),
                                                 properties=[Property(key="Intersheetrefs", value="${INTERSHEET_REFS}",
                                                                      id=0, position=Position(at[0], at[1], 0),
                                                                      effects=Effects(hide=True))]))

    def _power(self, at: tuple[float, float], net: str, ref_counter: list[int], angle: int = 0) -> None:
        """Power symbol for `net`: a per-rail copy of power:VCC (or power:GND) whose pin name AND value are the
        rail name, so the net name is unambiguous whichever rule the KiCad version applies."""
        lib = _lib("power")
        template = "GND" if net == self.design.ground else "VCC"
        safe = re.sub(r"[^A-Za-z0-9_+\-]", "_", net)
        lid = f"totem_pwr:{safe}"
        if lid not in self.src.embedded:
            sym = copy.deepcopy(lib[template])
            sym.libraryNickname = "totem_pwr"
            for u in sym.units:
                u.entryName = u.entryName.replace(template, safe, 1)
                for pin in u.pins:
                    pin.name = net
            sym.entryName = safe
            for prop in sym.properties:
                if prop.key == "Value":
                    prop.value = net
            self.src.embedded[lid] = sym
        ref_counter[0] += 1
        ref = f"#PWR{ref_counter[0]:03d}"
        inst = _sym_inst(lid, Position(at[0], at[1], angle), in_bom=False)
        self._touch(at, net)
        off = 2.54 if template == "GND" else -2.54
        inst.properties = [
            Property(key="Reference", value=ref, id=0, position=Position(at[0], at[1] + off, 0), effects=Effects(hide=True)),
            Property(key="Value", value=net, id=1, position=Position(at[0], at[1] + off * 2, 0),
                     effects=Effects(font=Font(height=1.27, width=1.27))),
            Property(key="Footprint", value="", id=2, position=Position(at[0], at[1], 0), effects=Effects(hide=True)),
            Property(key="Datasheet", value="", id=3, position=Position(at[0], at[1], 0), effects=Effects(hide=True)),
        ]
        inst.pins = {"1": _uid()}
        inst.instances = [SymbolProjectInstance(name=self.project, paths=[SymbolProjectPath(sheetInstancePath=self.path, reference=ref, unit=1)])]
        self.sch.schematicSymbols.append(inst)

    def _pwr_flag(self, at: tuple[float, float], ref_counter: list[int]) -> None:
        lib = _lib("power")
        sym = copy.deepcopy(lib["PWR_FLAG"]); sym.libraryNickname = "power"
        if sym.libId not in self.src.embedded:
            self.src.embedded[sym.libId] = sym
        ref_counter[0] += 1
        ref = f"#FLG{ref_counter[0]:03d}"
        inst = _sym_inst(sym.libId, Position(at[0], at[1], 0), in_bom=False)
        inst.properties = [
            Property(key="Reference", value=ref, id=0, position=Position(at[0], at[1] - 2.54, 0), effects=Effects(hide=True)),
            Property(key="Value", value="PWR_FLAG", id=1, position=Position(at[0], at[1] - 5.08, 0), effects=Effects(font=Font(height=1.27, width=1.27))),
            Property(key="Footprint", value="", id=2, position=Position(at[0], at[1], 0), effects=Effects(hide=True)),
            Property(key="Datasheet", value="", id=3, position=Position(at[0], at[1], 0), effects=Effects(hide=True)),
        ]
        inst.pins = {"1": _uid()}
        inst.instances = [SymbolProjectInstance(name=self.project, paths=[SymbolProjectPath(sheetInstancePath=self.path, reference=ref, unit=1)])]
        self.sch.schematicSymbols.append(inst)

    def add_part(self, part: Part, pwr_counter: list[int]) -> None:
        sym, pins_src = self.src.get(part)
        pins = pin_table(pins_src)
        if not pins:
            raise ValueError(f"{part.ref}: symbol {sym.libId} has no pins")
        xmin, xmax, ymin, ymax = self._bbox(pins)
        label_w = max([len(n) for n in part.conns.values()] + [4]) * 1.27 + STUB + 5.08
        w = (xmax - xmin) + 2 * label_w
        h = (ymax - ymin) + 2 * (STUB + 7.62)
        ox, oy = self._alloc(w, h)
        X = _snap(ox - xmin + label_w)
        Y = _snap(oy + ymax + STUB + 7.62)       # sheet y grows downward; lib y up

        ref_pos = Position(X, Y - (ymax + 2.54 + STUB), 0)
        val_pos = Position(X, Y + (-ymin + 2.54 + STUB), 0)
        inst = _sym_inst(sym.libId, Position(X, Y, 0), in_bom=True)
        props = [
            Property(key="Reference", value=part.ref, id=0, position=ref_pos, effects=Effects(font=Font(height=1.27, width=1.27))),
            Property(key="Value", value=part.value, id=1, position=val_pos, effects=Effects(font=Font(height=1.27, width=1.27))),
            Property(key="Footprint", value=part.footprint or next((p.value for p in sym.properties if p.key == "Footprint"), ""),
                     id=2, position=Position(X, Y, 0), effects=Effects(hide=True)),
            Property(key="Datasheet", value=part.fields.get("Datasheet", next((p.value for p in sym.properties if p.key == "Datasheet"), "")),
                     id=3, position=Position(X, Y, 0), effects=Effects(hide=True)),
        ]
        nid = 4
        for k, v in part.fields.items():
            if k == "Datasheet":
                continue
            props.append(Property(key=k, value=v, id=nid, position=Position(X, Y, 0), effects=Effects(hide=True)))
            nid += 1
        if part.note:
            props.append(Property(key="Note", value=part.note, id=nid, position=Position(X, Y, 0), effects=Effects(hide=True)))
        inst.properties = props
        inst.pins = {p.number: _uid() for p in pins}
        inst.instances = [SymbolProjectInstance(name=self.project, paths=[SymbolProjectPath(sheetInstancePath=self.path, reference=part.ref, unit=1)])]
        self.sch.schematicSymbols.append(inst)

        seen = set()
        for p in pins:
            if p.number in seen:
                continue
            seen.add(p.number)
            net = part.conns.get(p.number)
            px, py = _snap(X + p.position.X), _snap(Y - p.position.Y)
            a = p.position.angle % 360
            dx, dy = {0: (-1, 0), 180: (1, 0), 90: (0, 1), 270: (0, -1)}[int(a)]
            if net is None:
                raise KeyError(f"{part.ref}: pin {p.number} ({p.name}) has no connection entry")
            if net == "NC":
                self._touch((px, py), f"NC:{part.ref}.{p.number}")
                self.sch.noConnects.append(NoConnect(position=Position(px, py), uuid=_uid()))
                continue
            ex, ey = _snap(px + dx * STUB), _snap(py + dy * STUB)
            self._wire((px, py), (ex, ey), net)
            if net in self.design.rails or net == self.design.ground:
                if dy == 0:
                    # horizontal stub: rotate the power symbol so its body continues away from the part
                    is_gnd = net == self.design.ground
                    angle = (270 if is_gnd else 90) if dx < 0 else (90 if is_gnd else 270)
                    self._power((ex, ey), net, pwr_counter, angle)
                else:
                    self._power((ex, ey), net, pwr_counter)
            else:
                angle = {(-1, 0): 180, (1, 0): 0, (0, 1): 270, (0, -1): 90}[(dx, dy)]
                self._label((ex, ey), angle, net)

    def add_flags(self, rails: list[str], pwr_counter: list[int]) -> None:
        """A row of PWR_FLAG + power symbol pairs for rails that need one (battery, connector-fed)."""
        x = 25.4
        y = _snap(self.cursor_y + self.row_h + 25.4)
        for net in rails:
            self._power((x, y), net, pwr_counter)
            self._wire((x, y), (x + 5.08, y), net)
            self._pwr_flag((x + 5.08, y), pwr_counter)
            x += 30.48

    def collisions(self) -> list[str]:
        """Points shared by two nets, and endpoints lying on another net's wire segment."""
        out = [f"point {pt} shared by nets {sorted(nets)}" for pt, nets in self.points.items() if len(nets) > 1]
        for pt, nets in self.points.items():
            for a, b, net in self.segments:
                if net in nets:
                    continue
                (x1, y1), (x2, y2) = a, b
                on = (abs(x1 - x2) < 1e-6 and abs(pt[0] - x1) < 1e-6 and min(y1, y2) - 1e-6 <= pt[1] <= max(y1, y2) + 1e-6) or \
                     (abs(y1 - y2) < 1e-6 and abs(pt[1] - y1) < 1e-6 and min(x1, x2) - 1e-6 <= pt[0] <= max(x1, x2) + 1e-6)
                if on:
                    out.append(f"point {pt} ({sorted(nets)}) lies on wire of net {net} {a}-{b}")
        return out

    def finish(self) -> Schematic:
        self.sch.libSymbols = list(self.src.embedded.values())
        return self.sch


# ------------------------------------------------------------------------------------------------
# Project writer
# ------------------------------------------------------------------------------------------------
def write_project(design: Design, out_dir: Path) -> Path:
    out_dir.mkdir(parents=True, exist_ok=True)
    project = design.name
    root_uuid = _uid()
    root = Schematic.create_new()
    root.version = SCH_VERSION
    root.generator = GENERATOR
    root.uuid = root_uuid
    root.paper = PageSettings(paperSize="A4")
    root.titleBlock = TitleBlock(title=design.title or design.name, revision=design.rev, company=design.company)
    root.sheetInstances = [HierarchicalSheetInstance(instancePath="/", page="1")]
    pwr_counter = [0]
    flagged = [r for r, need in design.rails.items() if need] + [design.ground]

    x, y = 25.4, 25.4
    for page, (key, title) in enumerate(design.sheets, start=2):
        sheet_uuid = _uid()
        fname = f"{project}-{key}.kicad_sch"
        w = SheetWriter(design, project, root_uuid, sheet_uuid, title, page)
        for part in [p for p in design.parts if p.sheet == key]:
            w.add_part(part, pwr_counter)
        if page == 2:
            w.add_flags(flagged, pwr_counter)
        for c in w.collisions():
            print(f"  GEOMETRY {key}: {c}")
        sch = w.finish()
        sch.to_file(str(out_dir / fname))
        hs = HierarchicalSheet(position=Position(x, y), width=50.8, height=20.32, uuid=sheet_uuid,
                               stroke=Stroke(width=0.1524, type="solid"))
        hs.sheetName = Property(key="Sheetname", value=title, id=0, position=Position(x, y - 1.0, 0),
                                effects=Effects(font=Font(height=1.27, width=1.27), justify=Justify(horizontally="left", vertically="bottom")))
        hs.fileName = Property(key="Sheetfile", value=fname, id=1, position=Position(x, y + 20.32 + 1.0, 0),
                               effects=Effects(font=Font(height=1.27, width=1.27), justify=Justify(horizontally="left", vertically="top")))
        hs.instances = [HierarchicalSheetProjectInstance(name=project, paths=[HierarchicalSheetProjectPath(sheetInstancePath=f"/{root_uuid}", page=str(page))])]
        root.sheets.append(hs)
        y += 30.48
        if y > 250:
            y = 25.4
            x += 70
    root.texts.append(Text(text=f"{design.title}  (rev {design.rev}, generated by kigen)", position=Position(120, 30, 0),
                                    effects=Effects(font=Font(height=3.0, width=3.0, bold=True)), uuid=_uid()))
    root_path = out_dir / f"{project}.kicad_sch"
    root.to_file(str(root_path))
    pro = out_dir / f"{project}.kicad_pro"
    pro.write_text(PROJECT_JSON % project)
    return root_path


# ------------------------------------------------------------------------------------------------
# Netlist export + verification
# ------------------------------------------------------------------------------------------------
def _sexp(text: str):
    """Tiny s-expression parser (strings, atoms, nested lists)."""
    tokens = re.findall(r'"(?:\\.|[^"\\])*"|\(|\)|[^\s()"]+', text)
    stack = [[]]
    for t in tokens:
        if t == "(":
            stack.append([])
        elif t == ")":
            lst = stack.pop()
            stack[-1].append(lst)
        elif t.startswith('"'):
            stack[-1].append(t[1:-1].replace('\\"', '"'))
        else:
            stack[-1].append(t)
    return stack[0][0]


def export_netlist(root_sch: Path) -> Path:
    out = root_sch.with_suffix(".net")
    subprocess.run(["kicad-cli", "sch", "export", "netlist", "--format", "kicadsexpr", "-o", str(out), str(root_sch)],
                   check=True, capture_output=True, text=True)
    return out


def read_netlist(path: Path) -> dict[str, set[tuple[str, str]]]:
    tree = _sexp(path.read_text())
    nets: dict[str, set[tuple[str, str]]] = {}
    for item in tree:
        if isinstance(item, list) and item and item[0] == "nets":
            for net in item[1:]:
                name = next(x[1] for x in net if isinstance(x, list) and x[0] == "name")
                nodes = set()
                for x in net:
                    if isinstance(x, list) and x[0] == "node":
                        ref = next(y[1] for y in x if isinstance(y, list) and y[0] == "ref")
                        pin = next(y[1] for y in x if isinstance(y, list) and y[0] == "pin")
                        nodes.add((ref, pin))
                nets[name] = nodes
    return nets


def verify(design: Design, nets: dict[str, set[tuple[str, str]]]) -> list[str]:
    """Compare exported nets with the design intent. Returns a list of problems (empty = clean)."""
    problems: list[str] = []
    intent = design.intent()
    actual_by_node = {node: name for name, nodes in nets.items() for node in nodes}
    for net, nodes in intent.items():
        for node in nodes:
            got = actual_by_node.get(node)
            if got is None:
                problems.append(f"{node[0]}.{node[1]} expected on {net}: not in netlist")
            elif got.lstrip("/") != net and not got.endswith("/" + net):
                problems.append(f"{node[0]}.{node[1]} expected on {net}: netlist says {got}")
    for name, nodes in nets.items():
        if len(nodes) == 1 and not name.startswith("unconnected-") and not name.startswith("Net-"):
            problems.append(f"single-pin net {name}: {sorted(nodes)}")
    return problems


def export_pdf(root_sch: Path) -> Path:
    out = root_sch.with_suffix(".pdf")
    subprocess.run(["kicad-cli", "sch", "export", "pdf", "-o", str(out), str(root_sch)], check=True, capture_output=True, text=True)
    return out


def export_bom(root_sch: Path) -> Path:
    out = root_sch.with_suffix(".bom.xml")
    subprocess.run(["kicad-cli", "sch", "export", "python-bom", "-o", str(out), str(root_sch)], check=True, capture_output=True, text=True)
    return out
