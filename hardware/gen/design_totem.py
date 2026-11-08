"""TOTEM Rev B: netlist-level design of the tonneau main board and the caseback sensor flex.

NOTE (2026-11-08): the case + display pivoted from the custom tonneau to a SQUARE case + a
2.16" 480x480 square AMOLED (CO5300 + CST9220) — see `docs/display-square-panel-selection.md`
and the Rev C targets in `docs/pcb-rev-c-bom.md`. The board outline must change tonneau->square
and the display FPC must be repinned to the chosen panel. That is a KiCad regeneration + verify
task for the Track-A machine; it is NOT done in this file yet (no KiCad here to render/verify it).

Run `python build.py` (same folder) to generate the KiCad projects, netlists, PDFs and BOMs.

Pin tables for library parts come from KiCad 7's symbol libraries and are therefore verified.
Three ICs are PLACEHOLDERS whose pin numbering is NOT from a datasheet (the vendor sites were
unreachable while this was written): BHI260AP, nPM1300, AFE4500. Their pins are functional names
numbered 1..n and their footprints are courtyard-only outlines. Replace each with the real symbol
and footprint from the datasheet before layout; the nets around them are the design intent.

External component values marked "TBD" (RF matching, antenna pi-network, crystal load caps) are
to be taken from the chip and antenna vendors' reference designs and tuned on the bench.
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
    esp = {
        "GND": "GND", "3V3": "3V3", "EN": "ESP_EN",
        "IO0": "BOOT", "IO1": "BTN2", "IO2": "QSPI_D3", "IO3": "RTC_INT", "IO4": "QSPI_CLK", "IO5": "QSPI_CS",
        "IO6": "QSPI_D0", "IO7": "QSPI_D1", "IO8": "SDA", "IO9": "SCL", "IO10": "LORA_NSS", "IO11": "SPI_MOSI",
        "IO12": "SPI_SCK", "IO13": "SPI_MISO", "IO14": "LORA_DIO1", "IO15": "LORA_BUSY", "IO16": "LORA_NRST",
        "IO17": "SD_CS", "IO18": "QSPI_D2", "IO19": "USB_DN", "IO20": "USB_DP", "IO21": "NFC_CS",
        "IO26": "NC",                                   # PSRAM CS on modules with PSRAM
        "IO33": "MIC_CLK", "IO34": "MIC_DATA", "IO35": "PMIC_INT", "IO36": "AFE_INT", "IO37": "AFE_CS",
        "IO38": "IMU_CS", "IO39": "IMU_INT", "IO40": "TOUCH_INT", "IO41": "TOUCH_RST", "IO42": "NFC_IRQ",
        "TXD0": "TXD0", "RXD0": "RXD0", "IO45": "NC", "IO46": "ADS_DRDY", "IO47": "DISP_RST", "IO48": "ADS_CS",
    }
    P.append(part_by_names("U1", "MCU_Espressif", "ESP32-S3-MINI-1", "ESP32-S3-MINI-1-N4R2", esp, sheet=sh,
                           fields={"MPN": "ESP32-S3-MINI-1-N4R2"},
                           note="quad-PSRAM variant keeps IO33-IO37 free; IO45 strapping pin left open; IO26 unused"))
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
    for name, net in [("5V_DOCK", "VBUS"), ("USB_DP", "USB_DP"), ("USB_DN", "USB_DN"), ("GND", "GND"), ("EN", "ESP_EN"),
                      ("BOOT", "BOOT"), ("TXD0", "TXD0"), ("RXD0", "RXD0")]:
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
                  custom=CustomSymbol("TCXO_32MHz", [("1", "VC/NC", "no_connect", "L"), ("2", "GND", "power_in", "B"), ("3", "OUT", "output", "R"), ("4", "VCC", "power_in", "T")], TCXO_2520),
                  note="pin numbering varies by vendor: verify against the chosen TCXO datasheet"))
    C("TCXO_VDD", "GND", "100n")
    # TX path: RFO -> match -> switch RF1 ; RX path: RFI_P/N -> match -> switch RF2 ; RFC -> pi -> antenna
    L("LORA_RFO", "LORA_TX", "TBD", note="Semtech PA match"); C("LORA_TX", "GND", "TBD", note="Semtech PA match")
    L("LORA_RFI_P", "LORA_RX", "TBD", note="Semtech LNA match"); C("LORA_RFI_N", "GND", "TBD", note="Semtech LNA match")
    P.append(part_by_names("U5", "RF_Switch", "BGS12WN6E6327", "BGS12WN6E6327",
                           {"RF1": "LORA_TX", "RF2": "LORA_RX", "RFIN": "LORA_RFC", "VDD": "3V3", "GND": "GND", "CTRL": "LORA_DIO2"}, sheet=sh,
                           note="SPDT; CTRL from SX1262 DIO2 (DIO2 as RF switch control in firmware)"))
    C("3V3", "GND", "100n", note="RF switch")
    C("LORA_RFC", "GND", "TBD", note="antenna pi-net"); L("LORA_RFC", "LORA_ANT", "TBD", note="antenna pi-net"); C("LORA_ANT", "GND", "TBD", note="antenna pi-net")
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
    L("GNSS_RF", "GNSS_ANT", "TBD", note="antenna match per vendor")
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
    C("NFC_XTI", "GND", "TBD", note="crystal load"); C("NFC_XTO", "GND", "TBD", note="crystal load")
    # EMC filter + matching + antenna loop (differential), receiver taps
    L("NFC_RFO1", "NFC_F1", "TBD", note="EMC filter L"); L("NFC_RFO2", "NFC_F2", "TBD", note="EMC filter L")
    C("NFC_F1", "GND", "TBD", note="EMC filter C"); C("NFC_F2", "GND", "TBD", note="EMC filter C")
    C("NFC_F1", "NFC_ANT1", "TBD", note="series match"); C("NFC_F2", "NFC_ANT2", "TBD", note="series match")
    C("NFC_ANT1", "GND", "TBD", note="parallel match"); C("NFC_ANT2", "GND", "TBD", note="parallel match")
    R("NFC_ANT1", "NFC_RX1", "TBD", note="RX tap"); C("NFC_RX1", "NFC_RFI1", "TBD", note="RX tap")
    R("NFC_ANT2", "NFC_RX2", "TBD", note="RX tap"); C("NFC_RX2", "NFC_RFI2", "TBD", note="RX tap")
    P.append(Part("AE3", "Device", "Antenna_Loop", "NFC coil (flex loop under bezel)", {"1": "NFC_ANT1", "2": "NFC_ANT2"}, PAD2, sh,
                  note="PCB/flex loop antenna; 2 pads here"))

    # ---- Power sheet ---------------------------------------------------------------------------
    sh = "power"
    C, R, L, FB = passives(P, cnt, sh)
    pmic_pins = [
        ("1", "VBUS", "power_in", "L"), ("2", "VBAT", "power_in", "L"), ("3", "VSYS", "power_out", "R"),
        ("4", "VOUT1", "power_out", "R"), ("5", "SW1", "passive", "R"), ("6", "VOUT2", "power_out", "R"), ("7", "SW2", "passive", "R"),
        ("8", "SDA", "bidirectional", "L"), ("9", "SCL", "input", "L"), ("10", "GPIO0", "bidirectional", "R"), ("11", "GPIO1", "bidirectional", "R"),
        ("12", "SHPHLD", "input", "L"), ("13", "NTC", "input", "L"), ("14", "LED0", "output", "R"), ("15", "LED1", "output", "R"),
        ("16", "LSIN", "power_in", "L"), ("17", "LSOUT1", "power_out", "R"), ("18", "CC1", "input", "L"), ("19", "CC2", "input", "L"),
        ("20", "PVSS", "power_in", "B"), ("21", "AVSS", "power_in", "B"), ("22", "VSET1", "input", "L"), ("23", "VSET2", "input", "L"),
    ]
    P.append(Part("U8", "totem", "nPM1300_PLACEHOLDER", "PLACEHOLDER nPM1300-QEAA (pins NOT from datasheet)", {
        "1": "VBUS", "2": "VBAT", "3": "VSYS", "4": "3V3", "5": "BUCK1_SW", "6": "1V8", "7": "BUCK2_SW",
        "8": "SDA", "9": "SCL", "10": "PMIC_INT", "11": "NC", "12": "SHPHLD", "13": "BAT_NTC", "14": "NC", "15": "NC",
        "16": "NC", "17": "NC", "18": "NC", "19": "NC", "20": "GND", "21": "GND", "22": "VSET1", "23": "VSET2"}, "", sh,
        custom=CustomSymbol("nPM1300_PLACEHOLDER", pmic_pins, reference="U", description="PLACEHOLDER"),
        fields={"MPN": "nPM1300-QEAA (to verify)"},
        note="PLACEHOLDER: functional pins, numbering not from the datasheet; QFN32 5x5 courtyard. Charger + 2 bucks (3V3, 1V8) + fuel gauge + ship mode."))
    C("VBUS", "GND", "10u", C0603); C("VBAT", "GND", "10u", C0603); C("VSYS", "GND", "10u", C0603)
    L("BUCK1_SW", "3V3", "2u2", L_BUCK, note="buck1 inductor per PMIC ref"); C("3V3", "GND", "22u", C0603)
    L("BUCK2_SW", "1V8", "2u2", L_BUCK, note="buck2 inductor per PMIC ref"); C("1V8", "GND", "22u", C0603)
    R("VSET1", "GND", "TBD", note="buck1 = 3.3 V select per datasheet"); R("VSET2", "GND", "TBD", note="buck2 = 1.8 V select per datasheet")
    R("BAT_NTC", "GND", "10k", note="NTC on the cell, or 10k fixed if the cell has none")
    P.append(Part(cnt("SW"), "Switch", "SW_Push", "power / ship", {"1": "SHPHLD", "2": "GND"}, SW_SIDE, sh))
    P.append(Part("BT1", "Device", "Battery_Cell", "Li-Po 1S 400 mAh 352545 + PCM", {"1": "VBAT", "2": "GND"}, JST_SH2, sh))
    FB("3V3", "3V3A", "600R@100MHz", note="quiet analog rail for PPG/EDA/temperature"); C("3V3A", "GND", "10u", C0603); C("3V3A", "GND", "100n")
    FB("VBAT", "VLED", "600R@100MHz", note="LED driver supply straight from the cell"); C("VLED", "GND", "22u", C0603)

    # ---- Peripherals sheet: RTC, haptics, storage, IMU ----------------------------------------
    sh = "periph"
    C, R, L, FB = passives(P, cnt, sh)
    P.append(part_by_names("U9", "Timer_RTC", "PCF85063ATL", "PCF85063ATL", {
        "OSCI": "RTC_OSCI", "OSCO": "RTC_OSCO", "CLKOE": "GND", "~{INT}": "RTC_INT", "VSS": "GND", "SDA": "SDA", "SCL": "SCL",
        "NC": "NC", "CLKOUT": "NC", "VDD": "3V3"}, sheet=sh, note="RV-3028-C7 is the lower-power alternative (not in the KiCad 7 library)"))
    P.append(Part("Y3", "Device", "Crystal", "32.768 kHz 7 pF", {"1": "RTC_OSCI", "2": "RTC_OSCO"}, XTAL_3215, sh))
    C("3V3", "GND", "100n", note="RTC")
    P.append(part_by_names("U10", "Driver_Haptic", "DRV2605LDGS", "DRV2605L", {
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
        ("4", "SCx", "input", "L"), ("5", "SDx", "bidirectional", "L"), ("6", "SDO", "output", "R"), ("7", "CSB", "input", "L"),
        ("8", "HIRQ", "output", "R"), ("9", "PS", "input", "L"), ("10", "RESETN", "input", "L"),
        ("11", "M1SCx", "bidirectional", "R"), ("12", "M1SDx", "bidirectional", "R"), ("13", "JTAG", "no_connect", "R"),
    ]
    P.append(Part("U12", "totem", "BHI260AP_PLACEHOLDER", "PLACEHOLDER BHI260AP (pins NOT from datasheet)", {
        "1": "1V8", "2": "3V3", "3": "GND", "4": "SPI_SCK", "5": "SPI_MOSI", "6": "SPI_MISO", "7": "IMU_CS", "8": "IMU_INT",
        "9": "3V3", "10": "IMU_RSTN", "11": "NC", "12": "NC", "13": "NC"}, "", sh,
        custom=CustomSymbol("BHI260AP_PLACEHOLDER", imu_pins, description="PLACEHOLDER"), fields={"MPN": "BHI260AP"},
        note="PLACEHOLDER: functional pins; LGA-44 3.6x4.1 courtyard. VDD 1.8 V, VDDIO 3.3 V and PS=high for SPI are assumptions to verify."))
    C("1V8", "GND", "100n", note="IMU VDD"); C("3V3", "GND", "100n", note="IMU VDDIO"); R("3V3", "IMU_RSTN", "10k")

    # ---- Display + sensor-flex connector sheet -------------------------------------------------
    sh = "conn"
    C, R, L, FB = passives(P, cnt, sh)
    disp = ["GND", "1V8", "3V3", "QSPI_CS", "QSPI_CLK", "QSPI_D0", "QSPI_D1", "QSPI_D2", "QSPI_D3", "DISP_RST", "NC",
            "SDA", "SCL", "TOUCH_INT", "TOUCH_RST", "GND"] + ["NC"] * 8
    P.append(Part("J1", "Connector_Generic", "Conn_01x24", "AMOLED + touch FPC (pinout per panel)",
                  {str(i + 1): n for i, n in enumerate(disp)}, FH12_24, sh,
                  note="generic 24-pin assignment; replace with the chosen panel's FPC pinout (CO5300/SH8601-class QSPI AMOLED, CST9217 touch)"))
    C("1V8", "GND", "10u", C0603, note="display"); C("3V3", "GND", "10u", C0603, note="display")
    R("3V3", "TOUCH_RST", "10k"); R("3V3", "DISP_RST", "10k")
    flex = {1: "GND", 2: "GND", 3: "3V3A", 4: "3V3A", 5: "1V8", 6: "1V8", 7: "VLED", 8: "VLED", 9: "GND", 10: "GND",
            11: "SPI_SCK", 12: "SPI_MOSI", 13: "SPI_MISO", 14: "AFE_CS", 15: "AFE_INT", 16: "NC", 17: "ADS_CS", 18: "ADS_DRDY",
            19: "SDA", 20: "SCL", 21: "NC", 22: "GND"}
    P.append(Part("J2", "Connector_Generic", "Conn_02x20_Odd_Even", "to sensor flex (BM24-40 plug)",
                  {str(i): flex.get(i, "GND") for i in range(1, 41)}, BM24_PLUG, sh,
                  note="mates with J1 on the sensor flex; unused pins grounded for shielding"))

    rails = {"3V3": False, "1V8": False, "VSYS": False, "3V3A": True, "VLED": True, "VBAT": True, "VBUS": True}
    return Design(name="totem-main", parts=P, title="TOTEM main board", rails=rails, rev="B", company="TOTEM project",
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
            11: "SPI_SCK", 12: "SPI_MOSI", 13: "SPI_MISO", 14: "AFE_CS", 15: "AFE_INT", 16: "NC", 17: "ADS_CS", 18: "ADS_DRDY",
            19: "SDA", 20: "SCL", 21: "NC", 22: "GND"}
    P.append(Part("J1", "Connector_Generic", "Conn_02x20_Odd_Even", "to main board (BM24-40 receptacle)",
                  {str(i): flex.get(i, "GND") for i in range(1, 41)}, BM24_RECEPT, sh))
    C("3V3A", "GND", "10u", C0603); C("1V8", "GND", "1u"); C("VLED", "GND", "22u", C0603, note="LED pulse reservoir")

    afe_pins = [
        ("1", "RX_SUP", "power_in", "T"), ("2", "TX_SUP", "power_in", "T"), ("3", "IO_SUP", "power_in", "T"), ("4", "GND", "power_in", "B"),
        ("5", "TX1", "output", "R"), ("6", "TX2", "output", "R"), ("7", "TX3", "output", "R"), ("8", "TX4", "output", "R"),
        ("9", "PD1_INP", "input", "L"), ("10", "PD1_INM", "input", "L"), ("11", "PD2_INP", "input", "L"), ("12", "PD2_INM", "input", "L"),
        ("13", "ECG_EDA_INP", "input", "L"), ("14", "ECG_EDA_INM", "input", "L"),
        ("15", "SCLK", "input", "L"), ("16", "SDI", "input", "L"), ("17", "SDO", "output", "R"), ("18", "SEN", "input", "L"),
        ("19", "ADC_RDY", "output", "R"), ("20", "RESETZ", "input", "L"), ("21", "CLK", "input", "L"), ("22", "I2C_SPI_SEL", "input", "L"),
    ]
    P.append(Part("U1", "totem", "AFE4500_PLACEHOLDER", "PLACEHOLDER AFE4500 (pins NOT from datasheet)", {
        "1": "3V3A", "2": "VLED", "3": "3V3A", "4": "GND", "5": "LED_G1_K", "6": "LED_G2_K", "7": "LED_R_K", "8": "LED_IR_K",
        "9": "PD1_A", "10": "PD1_K", "11": "PD2_A", "12": "PD2_K", "13": "EDA_E1_F", "14": "EDA_E2_F",
        "15": "SPI_SCK", "16": "SPI_MOSI", "17": "SPI_MISO", "18": "AFE_CS", "19": "AFE_INT", "20": "AFE_RESETZ", "21": "NC", "22": "3V3A"}, "", sh,
        custom=CustomSymbol("AFE4500_PLACEHOLDER", afe_pins, description="PLACEHOLDER"), fields={"MPN": "AFE4500"},
        note="PLACEHOLDER: PPG (4 LED, 2 PD) + EDA/ECG electrode pair + SPI; pin names/numbers and supply pinning to verify against TI datasheet"))
    C("3V3A", "GND", "1u", note="AFE RX_SUP"); C("3V3A", "GND", "100n"); C("VLED", "GND", "1u", note="AFE TX_SUP")
    R("3V3A", "AFE_RESETZ", "10k")
    for ref_v, k in [("green 525 nm #1", "LED_G1_K"), ("green 525 nm #2", "LED_G2_K"), ("red 660 nm", "LED_R_K"), ("IR 940 nm", "LED_IR_K")]:
        P.append(Part(cnt("D"), "Device", "LED", f"PPG LED {ref_v}", {"1": k, "2": "VLED"}, LED0603, sh, note="K->AFE TXn, A->VLED; OSRAM SFH-class emitter"))
    P.append(Part(cnt("PD"), "Device", "D_Photo", "photodiode #1", {"1": "PD1_K", "2": "PD1_A"}, LED0805, sh, note="e.g. OSRAM SFH 2704-class, behind an opaque barrier"))
    P.append(Part(cnt("PD"), "Device", "D_Photo", "photodiode #2", {"1": "PD2_K", "2": "PD2_A"}, LED0805, sh))
    P.append(Part("E1", "Connector", "TestPoint", "EDA electrode 1 (Ti / 316L pad)", {"1": "EDA_E1"}, TP_BIG, sh))
    P.append(Part("E2", "Connector", "TestPoint", "EDA electrode 2 (Ti / 316L pad)", {"1": "EDA_E2"}, TP_BIG, sh))
    R("EDA_E1", "EDA_E1_F", "TBD", note="electrode series protection per AFE ref"); R("EDA_E2", "EDA_E2_F", "TBD", note="electrode series protection per AFE ref")
    # temperature: skin (ADD0=GND -> 0x48) and far side of the heat-flux sensor (ADD0=V+ -> 0x49)
    P.append(part_by_names("U2", "Sensor_Temperature", "TMP117xxDRV", "TMP117 skin", {"SCL": "SCL", "GND": "GND", "ALERT": "NC", "ADD0": "GND", "V+": "3V3A", "SDA": "SDA"}, sheet=sh,
                           note="skin side; short thermal path to the caseback"))
    P.append(part_by_names("U3", "Sensor_Temperature", "TMP117xxDRV", "TMP117 ambient", {"SCL": "SCL", "GND": "GND", "ALERT": "NC", "ADD0": "3V3A", "V+": "3V3A", "SDA": "SDA"}, sheet=sh))
    C("3V3A", "GND", "100n", note="TMP117"); C("3V3A", "GND", "100n", note="TMP117")
    # heat flux: gSKIN XM thermopile into a 24-bit ADC
    P.append(Part("HF1", "Device", "Thermocouple", "gSKIN XM heat-flux sensor", {"1": "HF_P", "2": "HF_N"}, PAD2, sh, note="Seebeck thermopile, microvolt output; 2 pads"))
    P.append(part_by_names("U4", "Analog_ADC", "ADS1220xPW", "ADS1220", {
        "SCLK": "SPI_SCK", "~{CS}": "ADS_CS", "CLK": "GND", "DGND": "GND", "AVSS": "GND", "AIN3/REFN1": "NC", "AIN2": "NC",
        "REFN0": "GND", "REFP0": "NC", "AIN1": "HF_N_S", "AIN0/REFP1": "HF_P_S", "AVDD": "3V3A", "DVDD": "3V3A", "~{DRDY}": "ADS_DRDY",
        "DOUT/~{DRDY}": "SPI_MISO", "DIN": "SPI_MOSI"}, sheet=sh, note="PGA 128, internal reference; TSSOP symbol - the 3x3 VQFN variant has a different pin map"))
    C("3V3A", "GND", "100n", note="ADS1220"); C("HF_P_S", "HF_N_S", "100n", note="differential input filter")
    R("HF_P", "HF_P_S", "1k", note="input RC"); R("HF_N", "HF_N_S", "1k", note="input RC")

    rails = {"3V3A": True, "1V8": True, "VLED": True}
    return Design(name="totem-sensor-flex", parts=P, title="TOTEM caseback sensor flex", rails=rails, rev="B", company="TOTEM project",
                  sheets=[("flex", "Sensor flex: PPG/EDA AFE, optics, temperature, heat flux")])
