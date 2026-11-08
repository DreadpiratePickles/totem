"""Area, height and power budget for the think2watch smartwatch in a Richard Mille-class tonneau case.

Every number is a datasheet-order-of-magnitude estimate for a feasibility pass, marked `~` in the
tables. Verify each against the current datasheet before layout. Edit PARTS and ENVELOPE and rerun:

    python scripts/watch_budget.py            # markdown tables on stdout
"""
from __future__ import annotations

from dataclasses import dataclass

# --- Envelope -----------------------------------------------------------------------------------
# NOTE (2026-11-08): the case pivoted from this custom tonneau to a SQUARE case sized to the 2.16"
# 480x480 square AMOLED (see docs/display-square-panel-selection.md). The numbers below are the
# ORIGINAL tonneau reference and are kept for comparison; a square re-run needs the measured panel
# + case dimensions (outline [est.]: ~47-50 mm realistic width), which are not yet calipered.
# Richard Mille RM 011-class tonneau: ~50 x 40 x 16 mm external. The curved tonneau outline and a
# ~1.5 mm wall leave an inner rectangle of roughly 44 x 32 mm for rigid PCB, plus crescents for flex.
ENVELOPE = {
    "name": "RM 011-class tonneau",
    "ext_l_mm": 50.0, "ext_w_mm": 40.0, "ext_h_mm": 16.0,
    "pcb_l_mm": 44.0, "pcb_w_mm": 32.0,          # usable rigid-board rectangle per layer
    "battery_mm": (35.0, 25.0, 4.5),             # Li-Po pouch that fits beside/below the PCB stack
    "battery_mah": 400,                          # ~0.10 mAh/mm^3 for a small pouch cell
}

# --- Height stack (mm), top to bottom -------------------------------------------------------------
STACK = [
    ("sapphire / glass crystal", 1.0),
    ("AMOLED + on-cell touch (flex panel)", 1.2),
    ("gap / adhesive", 0.3),
    ("main PCB top-side components (module is the tallest)", 2.5),
    ("main PCB (rigid-flex, 6-8 layer)", 0.8),
    ("main PCB bottom-side components", 1.6),
    ("battery pouch (400 mAh)", 4.5),
    ("sensor caseback flex + optics + heat-flux sensor", 1.6),
    ("caseback window / electrodes / wall", 1.0),
]


@dataclass
class Part:
    name: str
    role: str
    w: float            # footprint mm
    h: float
    z: float            # height mm
    where: str          # main-top | main-bottom | back | case
    ma: float           # daily-average current, mA, duty-weighted
    source: str         # "listed" (in the user's spec) | "needed" (missing from it) | "alt" (form change)
    note: str = ""

    @property
    def area(self) -> float:
        return self.w * self.h


PARTS: list[Part] = [
    # ---- what you listed ------------------------------------------------------------------------
    Part("BHI260AP", "6-axis IMU + Fuser2 sensor hub", 3.6, 4.1, 0.9, "main-top", 0.8, "listed",
         "this IS the accel+gyro; a second 'high-precision IMU' is redundant unless you want ADXL-class noise"),
    Part("MIA-M10Q", "GNSS receiver", 4.5, 4.5, 1.0, "main-top", 0.08, "listed",
         "~12 mA while tracking; budget assumes 10 min/day (SOS fix, route stamps)"),
    Part("SX1262 + TCXO + match", "LoRa transceiver", 9.0, 9.0, 1.2, "main-bottom", 0.06, "listed",
         "~118 mA at +22 dBm for ~100 ms bursts; RX ~5 mA; 4x4 chip + 32 MHz TCXO + RF switch + passives"),
    Part("ST25R3916 + match", "NFC (card emulation + reader)", 8.0, 8.0, 1.0, "main-bottom", 0.02, "listed",
         "5x5 QFN + matching; coil goes under the bezel on flex; payments need a secure element you cannot DIY"),
    Part("RV-3028-C7", "RTC (45 nA)", 3.2, 1.5, 0.8, "main-bottom", 0.0001, "listed", "any 32.768 kHz RTC; keeps time with SoC off"),
    Part("DRV2605L", "haptic driver", 3.0, 3.0, 0.9, "main-bottom", 0.006, "listed", "driver only; needs the motor below"),
    Part("LRA coin motor", "haptic actuator", 10.0, 10.0, 3.0, "case", 0.0, "needed", "Ø10 x 3 mm LRA; the DRV2605 drives it; sits in a case pocket, not on the PCB"),
    Part("SD-NAND (soldered microSD)", "local storage", 8.0, 6.0, 1.0, "main-bottom", 0.05, "alt",
         "same SPI/SDIO + FatFS as a card; a physical slot is 15x14.5x1.8 mm and a water path - not in this envelope"),
    Part("ESP32-S3-MINI-1 (Wi-Fi + BLE 5 + MCU)", "SoC module, 2.4 GHz antenna on-module", 15.4, 15.4, 2.4, "main-top", 3.5, "listed",
         "covers your Wi-Fi/BLE line AND the missing main processor; bare ESP32-S3R8 7x7 saves ~150 mm2 at RF-layout risk"),
    Part("PDM MEMS mic", "digital microphone", 3.5, 2.7, 1.0, "main-top", 0.1, "listed", "push-to-talk budget; wake-word listening costs ~1-2 mA more; needs an acoustic port + membrane for IP"),
    Part("AFE4500", "PPG + EDA/GSR + optional ECG analog front end", 3.0, 3.0, 0.7, "back", 0.0, "listed",
         "one AFE for two of your sensor lines; verify package/channel count in the TI datasheet"),
    Part("PPG optics: 4 LEDs + 2 PDs", "multi-wavelength PPG (2 green, red, IR)", 10.0, 10.0, 1.0, "back", 1.0, "listed",
         "osram SFH-class emitters + photodiodes around a central window; ~1 mA average with duty-cycled LEDs"),
    Part("EDA electrodes (2)", "skin conductance pads", 0.0, 0.0, 0.0, "case", 0.15, "listed", "two Ti or stainless pads on the caseback (and/or bezel), wired to the AFE4500"),
    Part("MAX30208 x2", "skin + ambient temperature (0.1 C)", 4.0, 2.0, 0.8, "back", 0.01, "listed", "one against the skin, one on the far side of the heat-flux sensor"),
    Part("gSKIN XM heat-flux", "core-temperature estimation", 4.4, 4.4, 0.6, "back", 0.01, "listed",
         "core temp = skin temp + f(heat flux); greenTEG's algorithm is licensed, you can fit your own"),
    # ---- missing from your list ---------------------------------------------------------------
    Part("Rect AMOLED 1.6-1.9 in + CST9217 touch", "display", 0.0, 0.0, 1.2, "case", 3.0, "needed",
         "QSPI panel (SH8601/CO5300 class, what the T-Watch Ultra uses); ~3 mA budget assumes an always-on dim face"),
    Part("Display FPC connectors x2", "panel + touch", 15.0, 6.0, 1.0, "main-top", 0.0, "needed", ""),
    Part("nPM1300 PMIC + passives", "charger, 2 bucks, fuel gauge, ship mode", 10.0, 6.0, 1.2, "main-bottom", 0.02, "needed",
         "or AXP2101 as LilyGO does; add a 1.8 V LDO for the BHI260AP domain"),
    Part("1.8 V LDO + level shift", "1.8 V sensor domain", 4.0, 3.0, 0.8, "main-bottom", 0.01, "needed", ""),
    Part("Li-Po 400 mAh 352545", "battery", 0.0, 0.0, 4.5, "case", 0.0, "needed", "the T-Watch Ultra's 1100 mAh cell does not fit; this is the single biggest trade"),
    Part("LoRa chip antenna + keepout", "sub-GHz antenna", 20.0, 8.0, 1.5, "main-bottom", 0.0, "needed",
         "needs a non-conductive case body; carbon TPT and titanium cases kill it"),
    Part("GNSS chip antenna + keepout", "L1 antenna, sky side", 12.0, 8.0, 1.5, "main-top", 0.0, "needed", "at 12 o'clock under a non-metal bezel"),
    Part("NFC coil (flex loop under bezel)", "13.56 MHz antenna", 0.0, 0.0, 0.2, "case", 0.0, "needed", "zero PCB area; tuned with the ST25R3916 matching"),
    Part("Pogo-pin connector (4-pin)", "charge + debug", 10.0, 3.0, 2.0, "case", 0.0, "needed", "USB-C is a water path; use pogo pins on the caseback"),
    Part("Side pushers x2-3", "buttons (RM-style)", 0.0, 0.0, 0.0, "case", 0.0, "needed", "tactile switches on the main board edge, actuated through the case wall"),
    Part("ESD, passives, test pads", "~200 placements", 14.0, 12.0, 0.6, "main-bottom", 0.0, "needed", "spread across both sides; counted once here"),
    Part("Wi-Fi sync bursts", "power line item only", 0.0, 0.0, 0.0, "case", 0.2, "needed", "two 60 s syncs/day at ~150 mA"),
]


def area_by_side() -> dict[str, float]:
    out: dict[str, float] = {}
    for p in PARTS:
        out[p.where] = out.get(p.where, 0.0) + p.area
    return out


def main() -> None:
    e = ENVELOPE
    pcb_area = e["pcb_l_mm"] * e["pcb_w_mm"]
    print(f"## Envelope: {e['name']}  {e['ext_l_mm']:.0f} x {e['ext_w_mm']:.0f} x {e['ext_h_mm']:.0f} mm external\n")
    print(f"Usable rigid PCB per layer: {e['pcb_l_mm']:.0f} x {e['pcb_w_mm']:.0f} mm = {pcb_area:.0f} mm2 (two sides = {2 * pcb_area:.0f} mm2).  "
          f"Battery pocket: {e['battery_mm'][0]:.0f} x {e['battery_mm'][1]:.0f} x {e['battery_mm'][2]:.1f} mm ~ {e['battery_mah']} mAh.\n")

    print("## Height stack\n")
    print("| layer | mm |\n|---|---:|")
    total = 0.0
    for name, mm in STACK:
        total += mm
        print(f"| {name} | {mm:.1f} |")
    print(f"| **total** | **{total:.1f}** |")
    print(f"\nExternal height {e['ext_h_mm']:.0f} mm, stack {total:.1f} mm -> {e['ext_h_mm'] - total:.1f} mm margin for case walls/curvature. "
          f"(A 12 mm RM 035-class case would need the 2.5 mm module replaced by a bare 7x7 SoC and a 3.5 mm battery.)\n")

    print("## Footprint budget\n")
    print("| part | role | footprint mm | mm2 | side | ~mA avg | status |\n|---|---|---|---:|---|---:|---|")
    for p in PARTS:
        fp = f"{p.w:g} x {p.h:g} x {p.z:g}" if p.area else (f"h={p.z:g}" if p.z else "-")
        print(f"| {p.name} | {p.role} | {fp} | {p.area:.0f} | {p.where} | {p.ma:g} | {p.source} |")
    sides = area_by_side()
    print()
    print("| board side | used mm2 | available mm2 | fill |\n|---|---:|---:|---:|")
    for side in ("main-top", "main-bottom"):
        used = sides.get(side, 0.0)
        print(f"| {side} | {used:.0f} | {pcb_area:.0f} | {100 * used / pcb_area:.0f}% |")
    back = sides.get("back", 0.0)
    back_avail = 30.0 * 24.0
    print(f"| sensor caseback flex | {back:.0f} | {back_avail:.0f} | {100 * back / back_avail:.0f}% |")
    print("\nRule of thumb: a hand-routed dense wearable board lands at 55-70% fill once routing, keepouts and mechanical holes are in; above ~75% expect a respin.\n")

    print("## Power budget (daily average)\n")
    total_ma = sum(p.ma for p in PARTS)
    print("| line | ~mA avg |\n|---|---:|")
    for p in sorted((p for p in PARTS if p.ma > 0), key=lambda p: -p.ma):
        print(f"| {p.name} | {p.ma:.2f} |")
    print(f"| **total** | **{total_ma:.1f}** |")
    hours = e["battery_mah"] / total_ma
    print(f"\n{e['battery_mah']} mAh / {total_ma:.1f} mA = ~{hours:.0f} h (~{hours / 24:.1f} days). "
          f"Always-on wake-word listening (+1.5 mA) and a bright always-on display (+5 mA) pull it toward one day.\n")

    listed = [p for p in PARTS if p.source == "listed"]
    needed = [p for p in PARTS if p.source == "needed" and p.ma >= 0 and p.name != "Wi-Fi sync bursts"]
    alt = [p for p in PARTS if p.source == "alt"]
    print("## Counts\n")
    print(f"- Items from your spec, as placed parts: {len(listed)}")
    print(f"- Form changes to make your spec fit: {len(alt)} ({', '.join(p.name for p in alt)})")
    print(f"- Distinct additional component types required: {len(needed)}")
    print("- Plus ~200 passives/ESD placements, 2 PCBs (main rigid-flex + sensor flex), gaskets, crystal, caseback window, strap hardware.")


if __name__ == "__main__":
    main()
