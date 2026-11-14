"""Area, height and power budget for the TOTEM square-case smartwatch.

Every number is a datasheet-order-of-magnitude estimate for a feasibility pass, marked `~` in the
tables. Verify each against the current datasheet before layout. Edit PARTS and ENVELOPE and rerun:

    python tools/watch_budget.py
"""
from __future__ import annotations

from dataclasses import dataclass

# --- Envelope -----------------------------------------------------------------------------------
# Square case for the 2.16" 480x480 panel. The PCB is the 44 mm rounded square from boardgen.
# The previous RM 011 tonneau (50 x 40 x 16 mm, 44 x 32 mm PCB, 400 mAh, 4.5 mm cell) is the
# comparison printed at the bottom; it is no longer the design.
ENVELOPE = {
    "name": "square case, 2.16 in panel",
    "ext_l_mm": 46.0, "ext_w_mm": 46.0, "ext_h_mm": 9.5,
    "pcb_l_mm": 44.0, "pcb_w_mm": 44.0,
    "battery_mm": (30.0, 24.0, 3.0),             # flat pouch in the bottom pocket, not a curved cell
    "battery_mah": 300,                          # 30*24*3 mm3 * ~0.14 mAh/mm3
}

# Nested height stack (mm), top to bottom. Bottom parts sit in the same 3.0 mm as the cell,
# beside it, so they are not added again. A series stack (cell under the parts) is printed too.
STACK = [
    ("sapphire / glass crystal", 0.8),
    ("AMOLED + on-cell touch", 1.0),
    ("OCA / adhesive", 0.15),
    ("top components (QFN 0.85, WSON flash 0.8, chip antenna ~1.0; cap 1.2)", 1.2),
    ("main PCB, 6-layer", 0.8),
    ("bottom pocket: 3.0 mm cell, parts beside it at or under 2.0 mm", 3.0),
    ("caseback wall / sensor window", 0.6),
]

# The tonneau script this file used to print, kept so the delta is visible.
PREVIOUS = {
    "name": "RM 011-class tonneau (previous script)",
    "ext": (50.0, 40.0, 16.0),
    "pcb": (44.0, 32.0),
    "battery_mah": 400,
    "stack_mm": 14.5,             # that script's sum, with the module entered as 2.5 mm
    "stack_mm_corrected": 15.1,   # same stack with the real WROOM-1 height of 3.1 mm
}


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
    Part("MIA-M10Q", "GNSS receiver", 4.5, 4.5, 1.0, "main-top", 0.11, "listed",
         "Most of the day is the 28 uA backup (hot start). A few cyclic fixes, not continuous 12 mA tracking. 10 min of tracking would blow this line"),
    Part("SX1262 + TCXO + match", "LoRa transceiver", 9.0, 9.0, 1.2, "main-bottom", 0.10, "listed",
         "RX duty cycle about 2 percent of the 4.6 mA continuous receive, plus CAD before transmit and short TX bursts. Continuous receive alone would be half the old daily budget"),
    Part("ST25R3916 + match", "NFC (card emulation + reader)", 8.0, 8.0, 1.0, "main-bottom", 0.02, "listed",
         "5x5 QFN + matching; coil goes under the bezel on flex; payments need a secure element you cannot DIY"),
    Part("RV-3028-C7", "RTC (45 nA)", 3.2, 1.5, 0.8, "main-bottom", 0.0001, "listed", "any 32.768 kHz RTC; keeps time with SoC off"),
    Part("DRV2605L", "haptic driver", 3.0, 3.0, 0.9, "main-bottom", 0.006, "listed", "driver only; needs the motor below"),
    Part("LRA coin motor", "haptic actuator", 10.0, 10.0, 3.0, "case", 0.0, "needed", "Ø10 x 3 mm LRA; the DRV2605 drives it; sits in a case pocket, not on the PCB"),
    Part("SD-NAND (soldered microSD)", "local storage", 8.0, 6.0, 1.0, "main-bottom", 0.05, "alt",
         "same SPI/SDIO + FatFS as a card; a physical slot is 15x14.5x1.8 mm and a water path - not in this envelope"),
    Part("ESP32-S3R8 + W25Q128 + chip antenna", "bare SoC, 16 MB flash, 2.4 GHz antenna", 7.0, 7.0, 0.85, "main-top", 1.6, "listed",
         "QFN-56 is 0.85 mm. BLE stays connected in light sleep on the RV-3028 32.768 kHz clock at about 0.23 mA, plus radio bursts. Without that clock the same link is about 3.3 mA"),
    Part("PDM MEMS mic", "digital microphone", 3.5, 2.7, 1.0, "main-top", 0.1, "listed", "push-to-talk budget; wake-word listening costs ~1-2 mA more; needs an acoustic port + membrane for IP"),
    Part("MAX86141", "PPG-only optical AFE, 1.8 V", 2.05, 1.85, 0.5, "back", 0.0, "listed",
         "VDD_ANA and VDD_DIG are 1.7-2.0 V. SDO is level-shifted. VLED needs the cell at or above 3.1 V"),
    Part("PPG optics: 4 LEDs + 2 PDs", "multi-wavelength PPG (2 green, red, IR)", 10.0, 10.0, 1.0, "back", 1.0, "listed",
         "osram SFH-class emitters + photodiodes around a central window; ~1 mA average with duty-cycled LEDs"),
    Part("EDA electrodes", "dropped in Rev C", 0.0, 0.0, 0.0, "case", 0.0, "alt", "PPG-only flex; no EDA electrodes"),
    Part("MAX30208 x2", "skin + ambient temperature (0.1 C)", 4.0, 2.0, 0.8, "back", 0.01, "listed", "one against the skin, one on the far side of the heat-flux sensor"),
    Part("heat-flux path", "dropped in Rev C", 0.0, 0.0, 0.0, "back", 0.0, "alt", "skin TMP117 feeds the ECTemp model; ADS1220 is gone"),
    # ---- missing from your list ---------------------------------------------------------------
    Part("Square AMOLED 2.16 in 480x480 + CST9220", "display", 0.0, 0.0, 1.0, "case", 2.2, "needed",
         "CO5300 QSPI. ALS auto-brightness keeps the always-on face dim indoors and at night"),
    Part("Display FPC connectors x2", "panel + touch", 15.0, 6.0, 1.0, "main-top", 0.0, "needed", ""),
    Part("AXP2101 PMIC + passives", "charger, bucks, fuel gauge, ship mode", 5.0, 5.0, 0.9, "main-bottom", 0.02, "needed",
         "QFN-40. Pin-to-pad map is still functional, not the datasheet ball map. 1.8 V buck feeds the AFE and the IMU core"),
    Part("1.8 V LDO + level shift", "1.8 V sensor domain", 4.0, 3.0, 0.8, "main-bottom", 0.01, "needed", ""),
    Part("Li-Po flat pouch ~300 mAh", "battery", 30.0, 24.0, 3.0, "case", 0.0, "needed", "square-case pocket under the PCB. A 1000 mAh cell does not fit this thickness"),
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
    print(f"## Envelope: {e['name']}  {e['ext_l_mm']:.0f} x {e['ext_w_mm']:.0f} x {e['ext_h_mm']:.1f} mm external\n")
    print(f"Usable rigid PCB per layer: {e['pcb_l_mm']:.0f} x {e['pcb_w_mm']:.0f} mm = {pcb_area:.0f} mm2 (two sides = {2 * pcb_area:.0f} mm2).  "
          f"Battery pocket: {e['battery_mm'][0]:.0f} x {e['battery_mm'][1]:.0f} x {e['battery_mm'][2]:.1f} mm ~ {e['battery_mah']} mAh.\n")

    print("## Height stack\n")
    print("| layer | mm |\n|---|---:|")
    total = 0.0
    for name, mm in STACK:
        total += mm
        print(f"| {name} | {mm:.1f} |")
    print(f"| **total** | **{total:.1f}** |")
    print(f"\nNested stack {total:.1f} mm inside a {e['ext_h_mm']:.1f} mm external target "
          f"({e['ext_h_mm'] - total:.1f} mm left for the gasket, the crystal retainer and tolerance). "
          f"If the cell were stacked under the bottom parts instead of beside them, add about 1.6 mm.\n")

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
    print("- Plus ~200 passives/ESD placements, 2 PCBs (6-layer main + sensor flex), gaskets, crystal, caseback window, strap hardware.")
    p = PREVIOUS
    print("\n## Previous envelope\n")
    print(f"- {p['name']}: {p['ext'][0]:.0f} x {p['ext'][1]:.0f} x {p['ext'][2]:.0f} mm, "
          f"PCB {p['pcb'][0]:.0f} x {p['pcb'][1]:.0f} mm, {p['battery_mah']} mAh.")
    print(f"- That script's stack was {p['stack_mm']:.1f} mm, or {p['stack_mm_corrected']:.1f} mm once the "
          f"WROOM-1 is counted at its real 3.1 mm instead of 2.5 mm.")
    print(f"- This square re-run is a {p['stack_mm_corrected'] - total:.1f} mm thinner material stack than that corrected tonneau, "
          f"at {e['battery_mah']} mAh instead of {p['battery_mah']}.")


if __name__ == "__main__":
    main()
