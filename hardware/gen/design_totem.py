"""TOTEM Rev C: netlist-level design of the square main board and the caseback sensor flex.

Rev C (2026-11-08) vs Rev B: SQUARE case + 2.16" 480x480 square AMOLED (CO5300 + CST9220, was the
custom tonneau + 410x502); ESP32-S3-WROOM-1-N16R8 (8MB octal PSRAM / 16MB flash, was MINI-1-N4R2) with
the IO33-IO37 signals repinned off the octal-PSRAM lines; AXP2101 PMU (was nPM1300); PCF8563T RTC (was
PCF85063A); MAX86141 PPG-only AFE (was AFE4500 PPG+ECG/EDA); ADS1220 heat-flux path dropped; ambient-
light sensor added; 500 mAh cell (was 400). See `docs/pcb-rev-c-bom.md` and
`docs/display-square-panel-selection.md`.

Run `python build.py` (same folder) to generate the KiCad projects, netlists, PDFs and BOMs. It needs
kiutils and kicad-cli; on macOS/KiCad 10 set KICAD_SYMBOL_DIR / KICAD_FOOTPRINT_DIR to the app bundle
(see kigen.py / boardgen.py) and put kicad-cli on PATH.

Pin tables for KiCad library parts are resolved from the installed symbol library and are verified.
Four ICs are PLACEHOLDERS whose pin numbering is NOT from a datasheet: BHI260AP, AXP2101, MAX86141 and
the VEML7700-class ALS. Their pins are functional names numbered 1..n and their footprints are
courtyard-only outlines. Replace each with the real symbol and footprint from the datasheet before
layout; the nets around them are the design intent.

The RF match networks (LoRa/GNSS/NFC) and crystal load caps carry reference-design STARTING values
tagged "[est.]" in their notes -- they depend on the (still placeholder) antennas and must be tuned on
a VNA/bench before fab (HW-008); grep "\[est.\]" lists them. The board OUTLINE is square but its exact
size is a placeholder pending the panel 2D drawing + calipers.
"""
from __future__ import annotations

from kigen import CustomSymbol, Design, Part, part_by_names

# footprints -------------------------------------------------------------------------------------
C0402 = "Capacitor_SMD:C_0402_1005Metric"
C0603 = "Capacitor_SMD:C_0603_1608Metric"
R0402 = "Resistor_SMD:R_0402_1005Metric"
L0402 = "Inductor_SMD:L_0402_1005Metric"
L0603 = "Inductor_SMD:L_0603_1608Metric"
L_BUCK = "Inductor_SMD:L_0805_2012Metric"      # placeholder for a 2016/2520 power inductor
FB0603 = "Inductor_SMD:L_0603_1608Metric"
PAD2 = "Connector_PinHeader_1.27mm:PinHeader_1x02_P1.27mm_Vertical"   # two solder pads (wires / PCB coil)
TP = "TestPoint:TestPoint_Pad_1.5x1.5mm"
TP_BIG = "TestPoint:TestPoint_Pad_4.0x4.0mm"
XTAL_3215 = "Crystal:Crystal_SMD_3215-2Pin_3.2x1.5mm"
XTAL_2012 = "Crystal:Crystal_SMD_2012-2Pin_2.0x1.2mm"
TCXO_2520 = "Oscillator:Oscillator_SMD_ECS_2520MV-xxx-xx-4Pin_2.5x2.0mm"
ANT_CHIP = "RF_Antenna:Johanson_2450AT43F0100"    # placeholder outline; replace with the chosen 915 MHz / GNSS antenna
BM24_PLUG = "Connector_Hirose:Hirose_BM24_BM24-40DP-2-0.35V_2x20_P0.35mm_PowerPin2_Vertical"
BM24_RECEPT = "Connector_Hirose:Hirose_BM24_BM24-40DS-2-0.35V_2x20_P0.35mm_PowerPin2_Vertical"
FH12_24 = "Connector_FFC-FPC:Hirose_FH12-24S-0.5SH_1x24-1MP_P0.50mm_Horizontal"
SW_SIDE = "Button_Switch_SMD:SW_SPST_PTS810"
JST_SH2 = "Connector_JST:JST_SH_SM02B-SRSS-TB_1x02-1MP_P1.00mm_Horizontal"
LED0603 = "LED_SMD:LED_0603_1608Metric"
LED0805 = "LED_SMD:LED_0805_2012Metric"


class Counter:
    def __init__(self):
        self.n: dict[str, int] = {}

    def __call__(self, prefix: str) -> str:
        self.n[prefix] = self.n.get(prefix, 0) + 1
        return f"{prefix}{self.n[prefix]}"


def passives(parts: list[Part], cnt: Counter, sheet: str):
    def C(a, b, value, fp=C0402, note=""):
        parts.append(Part(cnt("C"), "Device", "C", value, {"1": a, "2": b}, fp, sheet, note=note))

    def R(a, b, value, fp=R0402, note=""):
        parts.append(Part(cnt("R"), "Device", "R", value, {"1": a, "2": b}, fp, sheet, note=note))

    def L(a, b, value, fp=L0402, note=""):
        parts.append(Part(cnt("L"), "Device", "L", value, {"1": a, "2": b}, fp, sheet, note=note))

    def FB(a, b, value, note=""):
        parts.append(Part(cnt("FB"), "Device", "FerriteBead", value, {"1": a, "2": b}, FB0603, sheet, note=note))

    return C, R, L, FB


# ================================================================================================
# MAIN BOARD
# ================================================================================================
def main_design() -> Design:
    P: list[Part] = []
    cnt = Counter()

    # ---- MCU sheet ----------------------------------------------------------------------------
    sh = "mcu"
    C, R, L, FB = passives(P, cnt, sh)
    # Rev C: ESP32-S3-WROOM-1-N16R8 (8 MB octal PSRAM / 16 MB flash). The octal PSRAM claims IO33-IO37
    # internally, and the WROOM-1 does not even bond out IO33/IO34, so the five Rev B signals that lived
    # on IO33-IO37 are relocated (see the note). USB is on the dedicated USB_D-/USB_D+ pins, not IO19/20.
    esp = {
        "GND": "GND", "3V3": "3V3", "EN": "ESP_EN",
        "IO0": "BOOT", "IO1": "BTN2", "IO2": "QSPI_D3", "IO3": "RTC_INT", "IO4": "QSPI_CLK", "IO5": "QSPI_CS",
        "IO6": "QSPI_D0", "IO7": "QSPI_D1", "IO8": "SDA", "IO9": "SCL", "IO10": "LORA_NSS", "IO11": "SPI_MOSI",
        "IO12": "SPI_SCK", "IO13": "SPI_MISO", "IO14": "LORA_DIO1", "IO15": "LORA_BUSY", "IO16": "LORA_NRST",
        "IO17": "SD_CS", "IO18": "QSPI_D2", "IO21": "NFC_CS",
        "USB_D-": "USB_DN", "USB_D+": "USB_DP",
        "IO35": "NC", "IO36": "NC", "IO37": "NC",       # octal-PSRAM lines on N16R8 -> leave unconnected
        "IO38": "IMU_CS", "IO39": "IMU_INT", "IO40": "TOUCH_INT", "IO41": "TOUCH_RST", "IO42": "NFC_IRQ",
        "IO45": "PMIC_INT", "IO46": "PPG_INT", "IO47": "DISP_RST", "IO48": "PPG_CS",
        "TXD0": "MIC_CLK", "RXD0": "MIC_DATA",          # UART0 repurposed; console runs over USB-CDC (dock)
    }
    P.append(part_by_names("U1", "RF_Module", "ESP32-S3-WROOM-1", "ESP32-S3-WROOM-1-N16R8", esp, sheet=sh,
                           fields={"MPN": "ESP32-S3-WROOM-1-N16R8"},
                           note="Rev C: octal-PSRAM N16R8. Repin off IO33-IO37 (octal PSRAM): MIC_CLK/MIC_DATA -> "
                                "TXD0/RXD0 (console moves to USB-CDC over the dock), PMIC_INT -> IO45, PPG_INT -> IO46, "
                                "PPG_CS -> IO48 (IO46/IO48 freed by dropping the ADS1220 heat-flux path). IO45/IO46 are "
                                "strapping pins used as idle-high interrupt inputs (verify boot levels); IO0 = BOOT strap."))
    C("3V3", "GND", "10u", C0603, note="at module 3V3 pin, WiFi TX bursts")
    C("3V3", "GND", "100n")
    R("3V3", "ESP_EN", "10k"); C("ESP_EN", "GND", "1u")
    R("3V3", "BOOT", "10k")
    R("3V3", "BTN2", "10k")
    R("3V3", "RTC_INT", "10k")
    R("3V3", "SDA", "4k7"); R("3V3", "SCL", "4k7")
    P.append(Part(cnt("SW"), "Switch", "SW_Push", "BOOT / menu", {"1": "BOOT", "2": "GND"}, SW_SIDE, sh))
    P.append(Part(cnt("SW"), "Switch", "SW_Push", "select", {"1": "BTN2", "2": "GND"}, SW_SIDE, sh))
    # USB over the pogo dock, through ESD
    P.append(part_by_names("U2", "Power_Protection", "USBLC6-2SC6", "USBLC6-2SC6",
                           {"I/O1": "USB_DP", "I/O2": "USB_DN", "GND": "GND", "VBUS": "VBUS"}, sheet=sh,
                           note="pins 1/6 and 3/4 are pass-through pairs; dock side and MCU side share the net here"))
    # UART0 (TXD0/RXD0) is repurposed to the PDM mic in Rev C, so the console/flashing runs over USB-CDC
    # on the dock's USB_DP/USB_DN pads -- no separate UART pogo pads.
    for name, net in [("5V_DOCK", "VBUS"), ("USB_DP", "USB_DP"), ("USB_DN", "USB_DN"), ("GND", "GND"), ("EN", "ESP_EN"),
                      ("BOOT", "BOOT")]:
        P.append(Part(cnt("TP"), "Connector", "TestPoint", f"POGO {name}", {"1": net}, TP, sh))
    # PDM microphone
    P.append(part_by_names("U3", "Sensor_Audio", "SPH0641LU4H-1", "SPH0641LU4H-1",
                           {"DATA": "MIC_DATA", "SEL": "GND", "GND": "GND", "CLOCK": "MIC_CLK", "VDD": "3V3"}, sheet=sh,
                           note="needs an acoustic port + waterproof membrane in the case"))
    C("3V3", "GND", "100n", note="mic")

    # ---- LoRa sheet ---------------------------------------------------------------------------
    sh = "lora"
    C, R, L, FB = passives(P, cnt, sh)
    P.append(part_by_names("U4", "RF", "SX1262IMLTRT", "SX1262", {
        "VDD_IN": "3V3", "VBAT": "3V3", "VBAT_IO": "3V3", "GND": "GND",
        "XTA": "TCXO_OUT", "XTB": "NC", "DIO3": "TCXO_VDD", "VREG": "LORA_VREG", "DCC_SW": "LORA_DCC",
        "DIO2": "LORA_DIO2", "DIO1": "LORA_DIO1", "BUSY": "LORA_BUSY", "~{RESET}": "LORA_NRST",
        "MISO": "SPI_MISO", "MOSI": "SPI_MOSI", "SCK": "SPI_SCK", "NSS": "LORA_NSS",
        "RFI_P": "LORA_RFI_P", "RFI_N": "LORA_RFI_N", "RFO": "LORA_RFO", "VR_PA": "LORA_VRPA"}, sheet=sh,
        fields={"MPN": "SX1262IMLTRT"}, note="DC-DC mode; TCXO on XTA powered by DIO3; DIO2 drives the RF switch"))
    C("3V3", "GND", "10u", C0603); C("3V3", "GND", "100n")
    L("LORA_DCC", "LORA_VREG", "15u", L0603, note="DC-DC inductor, Semtech ref")
    C("LORA_VREG", "GND", "470n"); C("LORA_VRPA", "GND", "47n", note="PA regulator, Semtech ref")
    P.append(Part("Y1", "totem", "TCXO_32MHz", "32 MHz TCXO 2520", {"1": "NC", "2": "GND", "3": "TCXO_OUT", "4": "TCXO_VDD"}, TCXO_2520, sh,
                  custom=CustomSymbol("TCXO_32MHz", [("1", "VC/NC", "no_connect", "L"), ("2", "GND", "power_in", "B"), ("3", "OUT", "output", "R"), ("4", "VCC", "passive", "T")], TCXO_2520),
                  note="pin numbering varies by vendor: verify against the chosen TCXO datasheet. VCC is typed passive "
                       "because it is fed by the SX1262 DIO3 regulator (a GPIO), not a power rail -- avoids a false ERC power-tree error."))
    C("TCXO_VDD", "GND", "100n")
    # TX path: RFO -> match -> switch RF1 ; RX path: RFI_P/N -> match -> switch RF2 ; RFC -> pi -> antenna
    L("LORA_RFO", "LORA_TX", "11n", note="SX1262 915MHz PA match [est. ref-design; VNA tune]"); C("LORA_TX", "GND", "1p5", note="SX1262 PA match shunt [est.; VNA tune]")
    L("LORA_RFI_P", "LORA_RX", "11n", note="SX1262 LNA match [est. ref-design; VNA tune]"); C("LORA_RFI_N", "GND", "1p5", note="SX1262 LNA match shunt [est.; VNA tune]")
    P.append(part_by_names("U5", "RF_Switch", "BGS12WN6E6327", "BGS12WN6E6327",
                           {"RF1": "LORA_TX", "RF2": "LORA_RX", "RFIN": "LORA_RFC", "VDD": "3V3", "GND": "GND", "CTRL": "LORA_DIO2"}, sheet=sh,
                           note="SPDT; CTRL from SX1262 DIO2 (DIO2 as RF switch control in firmware)"))
    C("3V3", "GND", "100n", note="RF switch")
    C("LORA_RFC", "GND", "1p", note="antenna pi-net [est.; depends on the chosen 915MHz antenna + VNA tune]"); L("LORA_RFC", "LORA_ANT", "12n", note="antenna pi-net [est.; VNA tune]"); C("LORA_ANT", "GND", "1p", note="antenna pi-net [est.; VNA tune]")
    P.append(Part("AE1", "Device", "Antenna_Chip", "sub-GHz chip antenna 915 MHz", {"1": "LORA_ANT", "2": "GND"}, ANT_CHIP, sh,
                  note="placeholder footprint; use the antenna vendor's footprint, keep-out and matching exactly; tune on-wrist"))

    # ---- GNSS sheet ---------------------------------------------------------------------------
    sh = "gnss"
    C, R, L, FB = passives(P, cnt, sh)
    P.append(part_by_names("U6", "RF_GPS", "MAX-M10S", "MAX-M10S", {
        "GND": "GND", "TXD": "GNSS_TXD", "RXD": "GNSS_RXD", "TIMEPULSE": "NC", "EXTINT": "NC", "V_BCKP": "3V3",
        "VCC_IO": "3V3", "VCC": "3V3", "~{RESET}": "NC", "RF_IN": "GNSS_RF", "LNA_EN": "NC", "VCC_RF": "NC",
        "VIO_SEL": "NC", "SDA": "SDA", "SCL": "SCL", "~{SAFEBOOT}": "NC"}, sheet=sh, fields={"MPN": "MAX-M10S-00B"},
        note="library-verified stand-in for the MIA-M10Q (same M10 core, 10.1x9.7 mm vs 4.5x4.5); I2C to the host, UART to test pads; VIO_SEL/RESET per integration manual"))
    C("3V3", "GND", "10u", C0603); C("3V3", "GND", "100n")
    L("GNSS_RF", "GNSS_ANT", "10n", note="GNSS passive-antenna match [est.; depends on the chosen patch + VNA tune]")
    P.append(Part("AE2", "Device", "Antenna_Chip", "GNSS L1 chip antenna", {"1": "GNSS_ANT", "2": "GND"}, ANT_CHIP, sh,
                  note="placeholder footprint; 12 o'clock edge under a non-metal bezel"))
    for name, net in [("GNSS_TXD", "GNSS_TXD"), ("GNSS_RXD", "GNSS_RXD")]:
        P.append(Part(cnt("TP"), "Connector", "TestPoint", name, {"1": net}, TP, sh))

    # ---- NFC sheet ----------------------------------------------------------------------------
    sh = "nfc"
    C, R, L, FB = passives(P, cnt, sh)
    P.append(part_by_names("U7", "RF_NFC", "ST25R3911B-AQF", "ST25R3911B (stand-in for ST25R3916)", {
        "VDD": "3V3", "VDD_IO": "3V3", "VSP_D": "NFC_VSP_D", "VSP_A": "NFC_VSP_A", "VSP_RF": "NFC_VSP_RF",
        "VSN_RF": "GND", "VSN_A": "GND", "VSN_D": "GND", "VSS": "GND", "EP": "GND",
        "XTI": "NFC_XTI", "XTO": "NFC_XTO", "RFO1": "NFC_RFO1", "RFO2": "NFC_RFO2", "RFI1": "NFC_RFI1", "RFI2": "NFC_RFI2",
        "AGD": "NFC_AGD", "CSI": "NC", "CSO": "NC", "IRQ": "NFC_IRQ", "MCU_CLK": "NC",
        "MISO": "SPI_MISO", "MOSI": "SPI_MOSI", "SCLK": "SPI_SCK", "/SS": "NFC_CS",
        "TRIM1_0": "NC", "TRIM1_1": "NC", "TRIM1_2": "NC", "TRIM1_3": "NC", "TRIM2_0": "NC", "TRIM2_1": "NC", "TRIM2_2": "NC", "TRIM2_3": "NC"},
        sheet=sh, fields={"MPN": "ST25R3916-AQWT (target)"},
        note="library-verified ST25R3911B symbol as stand-in; swap to ST25R3916 from its datasheet (same QFN32 family, pin map to verify). AAT trim pins unused."))
    C("3V3", "GND", "10u", C0603); C("3V3", "GND", "100n")
    for n in ("NFC_VSP_D", "NFC_VSP_A", "NFC_VSP_RF", "NFC_AGD"):
        C(n, "GND", "1u", note="regulator output decoupling, ST ref")
    P.append(Part("Y2", "Device", "Crystal", "27.12 MHz", {"1": "NFC_XTI", "2": "NFC_XTO"}, XTAL_2012, sh))
    C("NFC_XTI", "GND", "12p", note="27.12MHz crystal load [est.; set for the chosen crystal CL]"); C("NFC_XTO", "GND", "12p", note="27.12MHz crystal load [est.]")
    # EMC filter + matching + antenna loop (differential), receiver taps -- all [est.] starting values,
    # tune on a VNA against the real 13.56MHz loop antenna (ST25R3911B antenna-tuning app note).
    L("NFC_RFO1", "NFC_F1", "560n", note="EMC filter L [est.; VNA tune]"); L("NFC_RFO2", "NFC_F2", "560n", note="EMC filter L [est.; VNA tune]")
    C("NFC_F1", "GND", "220p", note="EMC filter C [est.; VNA tune]"); C("NFC_F2", "GND", "220p", note="EMC filter C [est.; VNA tune]")
    C("NFC_F1", "NFC_ANT1", "100p", note="series match [est.; VNA tune]"); C("NFC_F2", "NFC_ANT2", "100p", note="series match [est.; VNA tune]")
    C("NFC_ANT1", "GND", "47p", note="parallel match [est.; VNA tune]"); C("NFC_ANT2", "GND", "47p", note="parallel match [est.; VNA tune]")
    R("NFC_ANT1", "NFC_RX1", "1k", note="RX tap [est.]"); C("NFC_RX1", "NFC_RFI1", "27p", note="RX tap [est.]")
    R("NFC_ANT2", "NFC_RX2", "1k", note="RX tap [est.]"); C("NFC_RX2", "NFC_RFI2", "27p", note="RX tap [est.]")
    P.append(Part("AE3", "Device", "Antenna_Loop", "NFC coil (flex loop under bezel)", {"1": "NFC_ANT1", "2": "NFC_ANT2"}, PAD2, sh,
                  note="PCB/flex loop antenna; 2 pads here"))

    # ---- Power sheet ---------------------------------------------------------------------------
    sh = "power"
    C, R, L, FB = passives(P, cnt, sh)
    pmic_pins = [
        ("1", "VBUS", "power_in", "L"), ("2", "VBAT", "power_in", "L"), ("3", "VSYS", "power_out", "R"),
        ("4", "DCDC1", "power_out", "R"), ("5", "DC1LX", "passive", "R"), ("6", "DCDC3", "power_out", "R"), ("7", "DC3LX", "passive", "R"),
        ("8", "SDA", "bidirectional", "L"), ("9", "SCL", "input", "L"), ("10", "IRQ", "output", "R"),
        ("11", "PWRON", "input", "L"), ("12", "TS", "input", "L"),
        ("13", "AGND", "power_in", "B"), ("14", "PGND", "power_in", "B"),
    ]
    P.append(Part("U8", "totem", "AXP2101_PLACEHOLDER", "PLACEHOLDER AXP2101 (pins NOT from datasheet)", {
        "1": "VBUS", "2": "VBAT", "3": "VSYS", "4": "3V3", "5": "BUCK1_SW", "6": "1V8", "7": "BUCK2_SW",
        "8": "SDA", "9": "SCL", "10": "PMIC_INT", "11": "SHPHLD", "12": "BAT_NTC", "13": "GND", "14": "GND"},
        "Package_DFN_QFN:QFN-40-1EP_5x5mm_P0.4mm_EP3.6x3.6mm", sh,
        custom=CustomSymbol("AXP2101_PLACEHOLDER", pmic_pins, reference="U", description="PLACEHOLDER"),
        fields={"MPN": "AXP2101 (to verify)"},
        note="Rev C: real QFN-40 land pattern assigned; pin->pad is still PLACEHOLDER (functional pins on pads 1-14, "
             "re-map from the datasheet; the EP + pads 15-40 are left netless). "
             "I2C PMU: charger + DCDC1->3V3 (DC1LX inductor) + DCDC3->1V8 (DC3LX inductor) + fuel gauge + PWRON. "
             "Rails are I2C-configured (no external VSETn resistors). Replace with the datasheet symbol/footprint."))
    C("VBUS", "GND", "10u", C0603); C("VBAT", "GND", "10u", C0603); C("VSYS", "GND", "10u", C0603)
    L("BUCK1_SW", "3V3", "2u2", L_BUCK, note="buck1 inductor per PMIC ref"); C("3V3", "GND", "22u", C0603)
    L("BUCK2_SW", "1V8", "2u2", L_BUCK, note="buck2 inductor per PMIC ref"); C("1V8", "GND", "22u", C0603)
    R("BAT_NTC", "GND", "10k", note="NTC on the cell, or 10k fixed if the cell has none")
    P.append(Part(cnt("SW"), "Switch", "SW_Push", "power / ship", {"1": "SHPHLD", "2": "GND"}, SW_SIDE, sh))
    P.append(Part("BT1", "Device", "Battery_Cell", "Li-Po 1S 500 mAh (curved) + PCM", {"1": "VBAT", "2": "GND"}, JST_SH2, sh))
    FB("3V3", "3V3A", "600R@100MHz", note="quiet analog rail for PPG/EDA/temperature"); C("3V3A", "GND", "10u", C0603); C("3V3A", "GND", "100n")
    FB("VBAT", "VLED", "600R@100MHz", note="LED driver supply straight from the cell"); C("VLED", "GND", "22u", C0603)

    # ---- Peripherals sheet: RTC, haptics, storage, IMU ----------------------------------------
    sh = "periph"
    C, R, L, FB = passives(P, cnt, sh)
    P.append(part_by_names("U9", "Timer_RTC", "PCF8563T", "PCF8563T", {
        "OSCI": "RTC_OSCI", "OSCO": "RTC_OSCO", "~{INT}": "RTC_INT", "VSS": "GND", "SDA": "SDA", "SCL": "SCL",
        "CLKO": "NC", "VDD": "3V3"}, sheet=sh, note="Rev C: PCF8563T (owner spec); I2C, 32.768 kHz. CLKO unused."))
    P.append(Part("Y3", "Device", "Crystal", "32.768 kHz 7 pF", {"1": "RTC_OSCI", "2": "RTC_OSCO"}, XTAL_3215, sh))
    C("3V3", "GND", "100n", note="RTC")
    P.append(part_by_names("U10", "Driver", "DRV2605LDGS", "DRV2605L", {
        "REG": "HAP_REG", "SCL": "SCL", "SDA": "SDA", "IN/TRIG": "GND", "EN": "3V3", "VDD/NC": "3V3", "OUT+": "LRA_P", "GND": "GND",
        "OUT-": "LRA_N", "VDD": "3V3"}, sheet=sh, note="I2C-only control; EN tied high (use a GPIO later if standby current matters)"))
    C("HAP_REG", "GND", "1u"); C("3V3", "GND", "1u", note="DRV2605 VDD")
    P.append(Part("M1", "Motor", "Motor_DC", "LRA coin 10x3 mm", {"1": "LRA_P", "2": "LRA_N"}, PAD2, sh))
    P.append(Part("U11", "totem", "SD_NAND", "SD-NAND 4 GB (LGA-8, microSD protocol)", {
        "1": "SD_DAT2", "2": "SD_CS", "3": "SPI_MOSI", "4": "3V3", "5": "SPI_SCK", "6": "GND", "7": "SPI_MISO", "8": "SD_DAT1"}, "", sh,
        custom=CustomSymbol("SD_NAND", [("1", "DAT2", "bidirectional", "R"), ("2", "CD/DAT3", "bidirectional", "L"), ("3", "CMD", "bidirectional", "L"),
                                        ("4", "VDD", "power_in", "T"), ("5", "CLK", "input", "L"), ("6", "VSS", "power_in", "B"),
                                        ("7", "DAT0", "bidirectional", "R"), ("8", "DAT1", "bidirectional", "R")]),
        note="SPI mode: DAT3=CS, CMD=MOSI, DAT0=MISO; pads follow the microSD signal set, footprint from the chosen SD-NAND datasheet (8x6 LGA)"))
    R("3V3", "SD_DAT2", "10k"); R("3V3", "SD_DAT1", "10k"); C("3V3", "GND", "100n", note="SD-NAND"); C("3V3", "GND", "10u", C0603, note="SD-NAND")
    imu_pins = [
        ("1", "VDD", "power_in", "T"), ("2", "VDDIO", "power_in", "T"), ("3", "GND", "power_in", "B"),
        ("4", "SCx", "input", "L"), ("5", "SDx", "bidirectional", "L"), ("6", "SDO", "tri_state", "R"), ("7", "CSB", "input", "L"),
        ("8", "HIRQ", "output", "R"), ("9", "PS", "input", "L"), ("10", "RESETN", "input", "L"),
        ("11", "M1SCx", "bidirectional", "R"), ("12", "M1SDx", "bidirectional", "R"), ("13", "JTAG", "no_connect", "R"),
    ]
    P.append(Part("U12", "totem", "BHI260AP_PLACEHOLDER", "PLACEHOLDER BHI260AP (pins NOT from datasheet)", {
        "1": "1V8", "2": "3V3", "3": "GND", "4": "SPI_SCK", "5": "SPI_MOSI", "6": "SPI_MISO", "7": "IMU_CS", "8": "IMU_INT",
        "9": "3V3", "10": "IMU_RSTN", "11": "NC", "12": "NC", "13": "NC"}, "", sh,
        custom=CustomSymbol("BHI260AP_PLACEHOLDER", imu_pins, description="PLACEHOLDER"), fields={"MPN": "BHI260AP"},
        note="PLACEHOLDER: functional pins; LGA-44 3.6x4.1 courtyard. VDD 1.8 V, VDDIO 3.3 V and PS=high for SPI are assumptions to verify."))
    C("1V8", "GND", "100n", note="IMU VDD"); C("3V3", "GND", "100n", note="IMU VDDIO"); R("3V3", "IMU_RSTN", "10k")
    # Ambient-light sensor (Rev C add) for auto-brightness; I2C on the shared SDA/SCL bus.
    P.append(Part("U13", "totem", "ALS_PLACEHOLDER", "PLACEHOLDER VEML7700-class ALS (pins NOT from datasheet)", {
        "1": "SDA", "2": "SCL", "3": "3V3", "4": "GND"}, "", sh,
        custom=CustomSymbol("ALS_PLACEHOLDER", [("1", "SDA", "bidirectional", "L"), ("2", "SCL", "input", "L"),
                                                ("3", "VDD", "power_in", "T"), ("4", "GND", "power_in", "B")], description="PLACEHOLDER"),
        fields={"MPN": "VEML7700 (to verify)"},
        note="Rev C ADD: ambient-light sensor (I2C 0x10), VEML7700-class placeholder; mount behind a clear bezel "
             "window. Real package is a 4-pin side-view 6.8x2.35mm (no KiCad stock footprint) -- correctly-sized "
             "courtyard here; use the Vishay footprint."))
    C("3V3", "GND", "100n", note="ALS")

    # ---- Display + sensor-flex connector sheet -------------------------------------------------
    sh = "conn"
    C, R, L, FB = passives(P, cnt, sh)
    disp = ["GND", "1V8", "3V3", "QSPI_CS", "QSPI_CLK", "QSPI_D0", "QSPI_D1", "QSPI_D2", "QSPI_D3", "DISP_RST", "NC",
            "SDA", "SCL", "TOUCH_INT", "TOUCH_RST", "GND"] + ["NC"] * 8
    P.append(Part("J1", "Connector_Generic", "Conn_01x24", "AMOLED + touch FPC (pinout per panel)",
                  {str(i + 1): n for i, n in enumerate(disp)}, FH12_24, sh,
                  note="Rev C: 2.16\" 480x480 square AMOLED (CO5300 QSPI driver, CST9220 I2C touch). Generic 24-pin "
                       "assignment -- replace with the chosen panel's actual FPC pinout. See docs/display-square-panel-selection.md"))
    C("1V8", "GND", "10u", C0603, note="display"); C("3V3", "GND", "10u", C0603, note="display")
    R("3V3", "TOUCH_RST", "10k"); R("3V3", "DISP_RST", "10k")
    flex = {1: "GND", 2: "GND", 3: "3V3A", 4: "3V3A", 5: "1V8", 6: "1V8", 7: "VLED", 8: "VLED", 9: "GND", 10: "GND",
            11: "SPI_SCK", 12: "SPI_MOSI", 13: "SPI_MISO", 14: "PPG_CS", 15: "PPG_INT", 16: "NC", 17: "NC", 18: "NC",
            19: "SDA", 20: "SCL", 21: "NC", 22: "GND"}
    P.append(Part("J2", "Connector_Generic", "Conn_02x20_Odd_Even", "to sensor flex (BM24-40 plug)",
                  {str(i): flex.get(i, "GND") for i in range(1, 41)}, BM24_PLUG, sh,
                  note="mates with J1 on the sensor flex; unused pins grounded for shielding"))

    rails = {"3V3": False, "1V8": False, "VSYS": False, "3V3A": True, "VLED": True, "VBAT": True, "VBUS": True}
    return Design(name="totem-main", parts=P, title="TOTEM main board", rails=rails, rev="C", company="TOTEM project",
                  sheets=[("power", "Power: PMIC, battery, rails"), ("mcu", "MCU: ESP32-S3, dock, buttons, mic"),
                          ("lora", "LoRa: SX1262, TCXO, switch, antenna"), ("gnss", "GNSS: MAX-M10S + antenna"),
                          ("nfc", "NFC: ST25R39xx + coil"), ("periph", "RTC, haptics, SD-NAND, IMU hub"),
                          ("conn", "Display FPC and sensor-flex connector")])


# ================================================================================================
# SENSOR FLEX (caseback)
# ================================================================================================
def flex_design() -> Design:
    P: list[Part] = []
    cnt = Counter()
    sh = "flex"
    C, R, L, FB = passives(P, cnt, sh)
    flex = {1: "GND", 2: "GND", 3: "3V3A", 4: "3V3A", 5: "1V8", 6: "1V8", 7: "VLED", 8: "VLED", 9: "GND", 10: "GND",
            11: "SPI_SCK", 12: "SPI_MOSI", 13: "SPI_MISO", 14: "PPG_CS", 15: "PPG_INT", 16: "NC", 17: "NC", 18: "NC",
            19: "SDA", 20: "SCL", 21: "NC", 22: "GND"}
    P.append(Part("J1", "Connector_Generic", "Conn_02x20_Odd_Even", "to main board (BM24-40 receptacle)",
                  {str(i): flex.get(i, "GND") for i in range(1, 41)}, BM24_RECEPT, sh))
    C("3V3A", "GND", "10u", C0603); C("1V8", "GND", "1u"); C("VLED", "GND", "22u", C0603, note="LED pulse reservoir")

    # Rev C: MAX86141 PPG-only optical AFE (ECG/EDA dropped). 3 LED drivers + 2 photodiodes + SPI + INT.
    afe_pins = [
        ("1", "VDD_ANA", "power_in", "T"), ("2", "VLED", "power_in", "T"), ("3", "VDD_IO", "power_in", "T"), ("4", "GND", "power_in", "B"),
        ("5", "LED1", "output", "R"), ("6", "LED2", "output", "R"), ("7", "LED3", "output", "R"),
        ("8", "PD1_IN", "input", "L"), ("9", "PD2_IN", "input", "L"),
        ("10", "SCLK", "input", "L"), ("11", "SDI", "input", "L"), ("12", "SDO", "tri_state", "R"), ("13", "CSB", "input", "L"),
        ("14", "INTB", "output", "R"), ("15", "RESETB", "input", "L"),
    ]
    P.append(Part("U1", "totem", "MAX86141_PLACEHOLDER", "PLACEHOLDER MAX86141 (pins NOT from datasheet)", {
        "1": "3V3A", "2": "VLED", "3": "3V3A", "4": "GND", "5": "LED_G_K", "6": "LED_R_K", "7": "LED_IR_K",
        "8": "PD1_K", "9": "PD2_K",
        "10": "SPI_SCK", "11": "SPI_MOSI", "12": "SPI_MISO", "13": "PPG_CS", "14": "PPG_INT", "15": "PPG_RESETB"}, "", sh,
        custom=CustomSymbol("MAX86141_PLACEHOLDER", afe_pins, description="PLACEHOLDER"), fields={"MPN": "MAX86141"},
        note="Rev C PLACEHOLDER: PPG-only optical AFE (3 LED drivers, 2 PD, SPI + INT); pin names/numbers and supply "
             "pinning to verify against the ADI/Maxim datasheet. ECG/EDA and heat-flux removed vs Rev B. Real package "
             "is THIN-WLP-20 (2.0x1.85mm, 0.4mm, matrix balls) -- kept as a correctly-sized courtyard; use the vendor footprint."))
    C("3V3A", "GND", "1u", note="MAX86141 VDD_ANA"); C("3V3A", "GND", "100n"); C("VLED", "GND", "1u", note="MAX86141 VLED")
    R("3V3A", "PPG_RESETB", "10k")
    for ref_v, k in [("green 525 nm", "LED_G_K"), ("red 660 nm", "LED_R_K"), ("IR 940 nm", "LED_IR_K")]:
        P.append(Part(cnt("D"), "Device", "LED", f"PPG LED {ref_v}", {"1": k, "2": "VLED"}, LED0603, sh, note="K->MAX86141 LEDn driver, A->VLED; OSRAM SFH-class emitter"))
    P.append(Part(cnt("PD"), "Device", "D_Photo", "photodiode #1", {"1": "PD1_K", "2": "GND"}, LED0805, sh, note="e.g. OSRAM SFH 2704-class, behind an opaque barrier"))
    P.append(Part(cnt("PD"), "Device", "D_Photo", "photodiode #2", {"1": "PD2_K", "2": "GND"}, LED0805, sh))
    # temperature: skin (ADD0=GND -> 0x48) and ambient (ADD0=V+ -> 0x49)
    P.append(part_by_names("U2", "Sensor_Temperature", "TMP117xxDRV", "TMP117 skin", {"SCL": "SCL", "GND": "GND", "ALERT": "NC", "ADD0": "GND", "V+": "3V3A", "SDA": "SDA"}, sheet=sh,
                           note="skin side; short thermal path to the caseback"))
    P.append(part_by_names("U3", "Sensor_Temperature", "TMP117xxDRV", "TMP117 ambient", {"SCL": "SCL", "GND": "GND", "ALERT": "NC", "ADD0": "3V3A", "V+": "3V3A", "SDA": "SDA"}, sheet=sh))
    C("3V3A", "GND", "100n", note="TMP117"); C("3V3A", "GND", "100n", note="TMP117")
    # Rev C: heat-flux core-temp (gSKIN thermopile + ADS1220) dropped; skin TMP117 feeds the ECTemp model.

    rails = {"3V3A": True, "1V8": True, "VLED": True}
    return Design(name="totem-sensor-flex", parts=P, title="TOTEM caseback sensor flex", rails=rails, rev="C", company="TOTEM project",
                  sheets=[("flex", "Sensor flex: MAX86141 PPG optical AFE, optics, temperature")])
