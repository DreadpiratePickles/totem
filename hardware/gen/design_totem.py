"""TOTEM Rev C: netlist-level design of the square main board and the caseback sensor flex.

Rev C (square case, 2.16" 480x480 AMOLED) and the slimness pass:

* Compute is a bare ESP32-S3R8 (QFN-56, 7x7x0.85 mm, 8 MB octal PSRAM in the package) plus a
  W25Q128JVP (WSON-8, 6x5x0.8 mm, 16 MB quad flash) and a 2.4 GHz chip antenna. This replaces the
  ESP32-S3-WROOM-1-N16R8 module (18x25.5x3.1 mm), which set the thickness of the whole watch.
  The tradeoff is that the module's modular radio certification is gone: the pi-match is a starting
  network and has to be tuned on a VNA before this board is a radio. GPIO33-GPIO37 stay unconnected
  because the in-package octal PSRAM owns them.
* GPIO0, GPIO3, GPIO45 and GPIO46 are strapping pins. GPIO0 is the BOOT pin and keeps its pull-up.
  GPIO3, GPIO45 and GPIO46 have pull-downs only and no other load. A pull-up on GPIO45 would select
  the 1.8 V flash rail (the WSON is 3.3 V). A pull-up on GPIO46 makes the download combination
  GPIO0-low + GPIO46-high, which the datasheet calls invalid. GPIO3 has no internal resistor and
  must not float, because it selects the JTAG source.
* RTC, PMIC and PPG interrupts are open-drain and share one GPIO (SHARED_INT) with a 3.3 V pull-up.
  The firmware reads all three status registers on that line. NFC IRQ is brought to a test point
  and polled; it is push-pull and cannot join the wire-OR.
* Display reset and touch reset share one GPIO. PPG MISO is a dedicated GPIO after a 1.8 V to 3.3 V
  translator, because the MAX86141 SDO high is only VDD (1.8 V) and the translator does not tri-state.
* MAX86141 VDD_ANA and VDD_DIG are 1.7-2.0 V (absolute max 2.2 V). They are on the 1.8 V rail.
  SCLK, SDI and CSB are 3.3 V tolerant (VIH 1.4 V, absolute max 6 V). INT is open-drain and is
  pulled up to 3.3 V. VLED stays on the cell (3.1 V minimum, so optical measurements stop when the
  cell is below that).
* The cell is a flat pouch for the square case, not a curved tonneau cell.

See `docs/pcb-rev-c-bom.md` and `docs/display-square-panel-selection.md`.

Run `python build.py` (same folder) to generate the KiCad projects, netlists, PDFs and BOMs. It needs
kiutils and kicad-cli; on macOS/KiCad 10 set KICAD_SYMBOL_DIR / KICAD_FOOTPRINT_DIR to the app bundle
(see kigen.py / boardgen.py) and put kicad-cli on PATH.

Pin tables for KiCad library parts are resolved from the installed symbol library and are verified.
MAX86141 uses the datasheet WLP ball names. BHI260AP, the AXP2101, and the ALS still use functional
pin numbers on a correctly sized body, not the vendor ball map. Redraw those three from the datasheet
before fabrication. The nets around them are the design intent.

The RF match networks (LoRa/GNSS/NFC) and crystal load caps carry reference-design STARTING values
tagged "[est.]" in their notes -- they depend on the (still placeholder) antennas and must be tuned on
a VNA/bench before fab (HW-008); search the notes for "[est.]" to list them. The 44 mm outline
is the square-case target; confirm it against the panel drawing before fab.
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
ANT_CHIP = "RF_Antenna:Johanson_2450AT43F0100"    # 2.4 GHz land pattern used as a size stand-in for the sub-GHz and GNSS chip antennas
WIFI_ANT = "RF_Antenna:Johanson_2450AT18x100"     # 2450AT18A100, 2.4 GHz, about 1.6 x 0.8 mm, low profile
WLP_MAX86141 = "totem:MAX86141_WLP20"             # generated from the WLP ball map; see boardgen.max86141_wlp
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
    # Bare ESP32-S3R8. Pin names are the KiCad MCU_Espressif:ESP32-S3 symbol, which follows the
    # QFN-56 datasheet pin numbers (pin 1 = LNA_IN). GPIO15/16 are the symbol's XTAL_32K pins and
    # are used here as GPIO (the RTC has its own crystal). GPIO33-37 are NC: in-package octal PSRAM.
    esp = {
        "LNA_IN": "LNA_IN",
        "VDD3P3": "3V3", "VDD3P3_CPU": "3V3", "VDD3P3_RTC": "3V3", "VDDA": "VDDA", "GND": "GND",
        "CHIP_PU": "ESP_EN", "VDD_SPI": "VDD_SPI",
        "GPIO0": "BOOT", "GPIO1": "BTN2", "GPIO2": "QSPI_D3", "GPIO3": "NFC_IRQ",
        "GPIO4": "QSPI_CLK", "GPIO5": "QSPI_CS", "GPIO6": "QSPI_D0", "GPIO7": "QSPI_D1",
        "GPIO8": "SDA", "GPIO9": "SCL", "GPIO10": "LORA_NSS", "GPIO11": "SPI_MOSI",
        "GPIO12": "SPI_SCK", "GPIO13": "SPI_MISO", "GPIO14": "LORA_DIO1",
        "XTAL_32K_P": "RTC_CLKOUT", "XTAL_32K_N": "LORA_BUSY",  # GPIO15 32 kHz, GPIO16 LoRa BUSY
        "GPIO17": "SHARED_INT", "GPIO18": "QSPI_D2",
        "GPIO19/USB_D-": "USB_DN", "GPIO20/USB_D+": "USB_DP", "GPIO21": "IMU_INT",
        "SPICS1": "NC",                                          # GPIO26, unused
        "SPIHD": "FLASH_HD", "SPIWP": "FLASH_WP", "SPICS0": "FLASH_CS",
        "SPICLK": "FLASH_CLK", "SPIQ": "FLASH_Q", "SPID": "FLASH_D",
        "SPICLK_N": "DISP_TE", "SPICLK_P": "PPG_CS",            # GPIO47 tearing, GPIO48 PPG CS
        "GPIO33": "NC", "GPIO34": "NC", "GPIO35": "NC", "GPIO36": "NC", "GPIO37": "NC",
        "GPIO38": "IMU_CS", "MTCK": "NFC_CS", "MTDO": "TOUCH_INT",    # GPIO39 NFC CS, GPIO40 touch
        "MTDI": "PPG_MISO", "MTMS": "SD_CS",                          # GPIO41, GPIO42 SD CS
        "U0TXD": "MIC_CLK", "U0RXD": "MIC_DATA",                      # GPIO43, GPIO44
        "GPIO45": "STRAP45", "GPIO46": "STRAP46",
        "XTAL_P": "XTAL_P", "XTAL_N": "XTAL_N",
    }
    P.append(part_by_names("U1", "MCU_Espressif", "ESP32-S3", "ESP32-S3R8", esp, sheet=sh,
                           fields={"MPN": "ESP32-S3R8"},
                           note="Bare QFN-56, 7x7x0.85 mm, 8 MB octal PSRAM in package, no flash in package. "
                                "Replaces the 18x25.5x3.1 mm WROOM-1 so the top side can stay under 1.2 mm. "
                                "GPIO33-37 are the octal PSRAM bus and must be left open. GPIO45/46 are "
                                "strap pins with pull-downs only. GPIO3 is NFC IRQ and also has a pull-down: "
                                "the ST25 IRQ idles low, and the strap is ignored unless the JTAG eFuse is burned. "
                                "SHARED_INT is GPIO17 (RTC-capable) and is the open-drain wire-OR of the RTC, "
                                "the PMIC and the PPG AFE. PPG_MISO is the "
                                "level-shifted SDO and is not the shared SPI MISO. Radio match is [est.]."))
    C("3V3", "GND", "10u", C0603, note="at VDD3P3, WiFi TX bursts")
    C("3V3", "GND", "100n"); C("3V3", "GND", "100n", note="second VDD3P3 pin")
    C("3V3", "GND", "1u", note="VDD3P3_RTC, Espressif ref")
    FB("3V3", "VDDA", "600R@100MHz", note="VDDA ferrite, Espressif analog supply")
    C("VDDA", "GND", "1u"); C("VDDA", "GND", "100n")
    C("VDD_SPI", "GND", "1u", note="flash rail decoupling; VDD_SPI is a chip output at 3.3 V on the R8, do not tie it to 3V3")
    C("VDD_SPI", "GND", "100n")
    R("3V3", "ESP_EN", "10k"); C("ESP_EN", "GND", "1u", note="EN delay, Espressif ref")
    R("3V3", "BOOT", "10k", note="GPIO0 strap pull-up: high selects SPI boot, the button selects download")
    R("NFC_IRQ", "GND", "10k", note="GPIO3 pull-down. NFC IRQ is push-pull and idles low, so the strap stays low. Never burn EFUSE_STRAP_JTAG_SEL.")
    R("STRAP45", "GND", "10k", note="HARD RULE: GPIO45 pulldown only. A pull-up selects 1.8 V VDD_SPI and the 3.3 V flash will not run.")
    R("STRAP46", "GND", "10k", note="HARD RULE: GPIO46 pulldown only. GPIO0 low with GPIO46 high is an invalid boot combination.")
    R("3V3", "BTN2", "10k")
    R("3V3", "SHARED_INT", "10k", note="open-drain wire-OR on GPIO17: RV-3028 INT, AXP2101 IRQ, MAX86141 INT, VEML6035 INT")
    R("3V3", "SDA", "4k7"); R("3V3", "SCL", "4k7")
    # 16 MB quad flash on the chip's SPI0 pins. VCC is VDD_SPI, not the 3V3 plane.
    P.append(part_by_names("U16", "Memory_Flash", "W25Q128JVP", "W25Q128JVP", {
        "~{CS}": "FLASH_CS", "CLK": "FLASH_CLK", "DI/IO_{0}": "FLASH_D", "DO/IO_{1}": "FLASH_Q",
        "~{WP}/IO_{2}": "FLASH_WP", "~{HOLD}/~{RESET}/IO_{3}": "FLASH_HD", "VCC": "VDD_SPI", "GND": "GND", "EP": "GND",
    }, sheet=sh, fields={"MPN": "W25Q128JVPIQ"},
        note="16 MB quad SPI, WSON-8 6x5x0.8 mm. Quad so GPIO33-37 stay free for the in-package octal PSRAM."))
    C("VDD_SPI", "GND", "100n", note="flash VCC")
    P.append(Part("Y4", "Device", "Crystal", "40 MHz", {"1": "XTAL_P", "2": "XTAL_N"}, XTAL_2012, sh,
                  note="ESP32-S3 main crystal. Load caps are a starting value for a 40 MHz 8 pF part."))
    C("XTAL_P", "GND", "18p", note="40 MHz load [est.; set from the crystal CL and the trace]")
    C("XTAL_N", "GND", "18p", note="40 MHz load [est.]")
    # 2.4 GHz chip antenna on the 3 o'clock edge. Values are a starting pi, not a tuned match.
    # Fixed refs so the floorplan can put them on the short run from LNA_IN to the antenna.
    P.append(Part("C201", "Device", "C", "2.2p", {"1": "LNA_IN", "2": "RF_N1"}, C0402, sh,
                  note="ESP32-S3 LNA series [est.; VNA tune against the 2450AT18]"))
    P.append(Part("L201", "Device", "L", "2.7n", {"1": "RF_N1", "2": "RF_ANT"}, L0402, sh,
                  note="ESP32-S3 antenna series [est.; VNA tune]"))
    P.append(Part("C202", "Device", "C", "0.5p", {"1": "RF_ANT", "2": "GND"}, C0402, sh,
                  note="ESP32-S3 antenna shunt [est.; VNA tune]"))
    P.append(Part("AE4", "Device", "Antenna_Chip", "2.4 GHz chip antenna", {"1": "RF_ANT", "2": "GND"}, WIFI_ANT, sh,
                  note="Johanson 2450AT18A100 class. Keep-out is the copper-free region out to the board edge. "
                       "This is the part that makes a bare ESP32-S3 a radio, and it is not pre-certified."))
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
                           {"DATA": "MIC_DATA", "SEL": "GND", "GND": "GND", "CLOCK": "MIC_CLK", "VDD": "MIC_VDD"}, sheet=sh,
                           note="MIC_VDD is AXP2101 BLDO1 so the mic can be powered off. Needs an acoustic port and a waterproof membrane."))
    C("MIC_VDD", "GND", "100n", note="mic")
    # MAX86141 SDO is a 1.8 V push-pull. A dedicated translator output (not the shared MISO) because
    # the 1T45 does not tri-state when CS is high. DIR tied to VCCA means A (1.8 V) drives B (3.3 V).
    P.append(part_by_names("U14", "Logic_LevelTranslator", "SN74LVC1T45DCK", "SN74LVC1T45", {
        "A": "PPG_SDO", "B": "PPG_MISO", "DIR": "1V8", "VCCA": "1V8", "VCCB": "3V3", "GND": "GND",
    }, sheet=sh, note="SDO 1.8 V -> GPIO 3.3 V. Dedicated PPG_MISO (GPIO41). SC-70, about 1.1 mm."))
    R("PPG_SDO", "1V8", "100k", note="holds SDO idle-high while CS is high so the translator input does not float")
    C("1V8", "GND", "100n", note="translator VCCA"); C("3V3", "GND", "100n", note="translator VCCB")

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
        "GND": "GND", "TXD": "GNSS_TXD", "RXD": "GNSS_RXD", "TIMEPULSE": "GNSS_TP", "EXTINT": "GNSS_EXTINT", "V_BCKP": "GNSS_VBCKP",
        "VCC_IO": "GNSS_VIO", "VCC": "GNSS_VCC", "~{RESET}": "GNSS_RST", "RF_IN": "GNSS_RF", "LNA_EN": "NC", "VCC_RF": "NC",
        "VIO_SEL": "NC", "SDA": "SDA", "SCL": "SCL", "~{SAFEBOOT}": "NC"}, sheet=sh, fields={"MPN": "MAX-M10S-00B"},
        note="Stand-in for the MIA-M10Q. VCC and V_IO are switchable AXP LDOs. V_BCKP is the always-on RTCLDO so a hot start survives. RESET and EXTINT come from the I2C expander."))
    C("GNSS_VCC", "GND", "10u", C0603); C("GNSS_VCC", "GND", "100n"); C("GNSS_VIO", "GND", "100n"); C("GNSS_VBCKP", "GND", "100n")
    R("GNSS_VCC", "GNSS_RST", "10k", note="reset idle-high on the GNSS rail, not the always-on 3.3 V, so an off receiver is not back-powered")
    R("GNSS_VIO", "GNSS_EXTINT", "10k", note="EXTINT idle-high on V_IO")
    L("GNSS_RF", "GNSS_ANT", "10n", note="GNSS passive-antenna match [est.; depends on the chosen patch + VNA tune]")
    P.append(Part("AE2", "Device", "Antenna_Chip", "GNSS L1 chip antenna", {"1": "GNSS_ANT", "2": "GND"}, ANT_CHIP, sh,
                  note="placeholder footprint; 12 o'clock edge under a non-metal bezel"))
    for name, net in [("GNSS_TXD", "GNSS_TXD"), ("GNSS_RXD", "GNSS_RXD"), ("GNSS_TP", "GNSS_TP")]:
        P.append(Part(cnt("TP"), "Connector", "TestPoint", name, {"1": net}, TP, sh))

    # ---- NFC sheet ----------------------------------------------------------------------------
    sh = "nfc"
    C, R, L, FB = passives(P, cnt, sh)
    P.append(part_by_names("U7", "RF_NFC", "ST25R3911B-AQF", "ST25R3911B (stand-in for ST25R3916)", {
        "VDD": "NFC_VDD", "VDD_IO": "NFC_VDD", "VSP_D": "NFC_VSP_D", "VSP_A": "NFC_VSP_A", "VSP_RF": "NFC_VSP_RF",
        "VSN_RF": "GND", "VSN_A": "GND", "VSN_D": "GND", "VSS": "GND", "EP": "GND",
        "XTI": "NFC_XTI", "XTO": "NFC_XTO", "RFO1": "NFC_RFO1", "RFO2": "NFC_RFO2", "RFI1": "NFC_RFI1", "RFI2": "NFC_RFI2",
        "AGD": "NFC_AGD", "CSI": "NC", "CSO": "NC", "IRQ": "NFC_IRQ", "MCU_CLK": "NC",
        "MISO": "SPI_MISO", "MOSI": "SPI_MOSI", "SCLK": "SPI_SCK", "/SS": "NFC_CS_DEV",
        "TRIM1_0": "NC", "TRIM1_1": "NC", "TRIM1_2": "NC", "TRIM1_3": "NC", "TRIM2_0": "NC", "TRIM2_1": "NC", "TRIM2_2": "NC", "TRIM2_3": "NC"},
        sheet=sh, fields={"MPN": "ST25R3916-AQET"},
        note="ST25R3911B symbol is the stand-in. Order ST25R3916-AQET (0.55 mm, active) instead of AQWT (NRND, 1.0 mm). Same QFN-32 family; confirm the pin map on the AQET drawing. IRQ is push-pull, idles low, and drives GPIO3. It does not join the open-drain SHARED_INT wire-OR."))
    P.append(Part(cnt("TP"), "Connector", "TestPoint", "NFC_IRQ", {"1": "NFC_IRQ"}, TP, sh,
                  note="bring-up pad in parallel with GPIO3"))
    R("NFC_CS", "NFC_CS_DEV", "1k", note="limits back-power into the NFC die when NFC_VDD is off and the host still drives CS")
    C("NFC_VDD", "GND", "10u", C0603); C("NFC_VDD", "GND", "100n")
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
    # AXP2101 pin numbers are datasheet V1.4 Table 4-1. QFN pin 1 is the marked corner.
    # DCDC1 is 3.3 V (LX1/FB1/VIN1). DCDC4 is 1.8 V (LX4/FB4/VIN4): DCDC3 stops at 1.54 V.
    # DCDC5 is the switchable display rail. ALDOs and BLDO1 are the other switched domains.
    # VRTC is the always-on RTCLDO, set to 3.3 V in firmware, and feeds GNSS V_BCKP.
    # IRQ (pin 38) is open-drain. SDA is pin 39 and SCK is pin 40.
    axp_names = {
        1: ("CHGLED", "NC", "no_connect"), 2: ("VREF", "VREF", "passive"), 3: ("GND", "GND", "power_in"),
        4: ("FB3", "NC", "no_connect"), 5: ("LX3", "NC", "no_connect"), 6: ("VIN3", "NC", "no_connect"),
        7: ("VIN4", "VSYS", "power_in"), 8: ("LX4", "BUCK4_SW", "passive"), 9: ("FB4", "1V8", "passive"),
        10: ("CPULDOS", "NC", "no_connect"), 11: ("DLDO2", "NC", "no_connect"), 12: ("BLDO1", "MIC_VDD", "power_out"),
        13: ("BLDOIN", "VSYS", "power_in"), 14: ("BLDO2", "NC", "no_connect"), 15: ("ALDO4", "SD_VDD", "power_out"),
        16: ("ALDO3", "NFC_VDD", "power_out"), 17: ("ALDOIN", "VSYS", "power_in"), 18: ("ALDO1", "GNSS_VCC", "power_out"),
        19: ("ALDO2", "GNSS_VIO", "power_out"), 20: ("DLDO1", "NC", "no_connect"),
        21: ("FB1", "3V3", "passive"), 22: ("LX1", "BUCK1_SW", "passive"), 23: ("VIN1", "VSYS", "power_in"),
        24: ("VIN2", "VSYS", "power_in"), 25: ("LX2", "NC", "no_connect"), 26: ("FB2", "NC", "no_connect"),
        27: ("VBACKUP", "VBAT", "power_in"), 28: ("VRTC", "GNSS_VBCKP", "power_out"), 29: ("PWROK", "NC", "no_connect"),
        30: ("PWRON", "SHPHLD", "input"), 31: ("TS", "BAT_NTC", "input"), 32: ("GPIO1", "NC", "no_connect"),
        33: ("BAT", "VBAT", "power_in"), 34: ("VSYS", "VSYS", "power_out"), 35: ("SW", "DISP_SW", "passive"),
        36: ("VMID", "NC", "no_connect"), 37: ("VBUS", "VBUS", "power_in"),
        38: ("IRQ", "SHARED_INT", "open_collector"), 39: ("SDA", "SDA", "bidirectional"), 40: ("SCK", "SCL", "input"),
    }
    axp_sides = ["L"] * 10 + ["B"] * 10 + ["R"] * 10 + ["T"] * 10
    axp_pins = [(str(n), axp_names[n][0], axp_names[n][2], axp_sides[n - 1]) for n in range(1, 41)]
    axp_nets = {str(n): axp_names[n][1] for n in range(1, 41)}
    axp_nets["41"] = "GND"  # exposed pad, footprint pad 41
    P.append(Part("U8", "totem", "AXP2101", "AXP2101", axp_nets,
                  "Package_DFN_QFN:QFN-40-1EP_5x5mm_P0.4mm_EP3.6x3.6mm", sh,
                  custom=CustomSymbol("AXP2101", axp_pins + [("41", "EP", "power_in", "B")], reference="U",
                                      description="AXP2101 QFN-40, datasheet V1.4 pin numbers"),
                  fields={"MPN": "AXP2101"},
                  note="Datasheet V1.4. DCDC1 is 3.3 V. DCDC4 is 1.8 V because DCDC3 tops out at 1.54 V and stays off. "
                       "DCDC5 is the display rail. ALDO1 GNSS VCC, ALDO2 GNSS V_IO, ALDO3 NFC, ALDO4 SD-NAND, BLDO1 mic. "
                       "VRTC is the always-on 3.3 V RTCLDO for GNSS backup. IRQ is open-drain onto SHARED_INT."))
    C("VREF", "GND", "1u", note="AXP2101 VREF")
    C("VBUS", "GND", "10u", C0603); C("VBAT", "GND", "10u", C0603); C("VSYS", "GND", "22u", C0603, note="AXP2101 wants two 22 uF at VSYS; one shown, the second is the grid cap")
    L("BUCK1_SW", "3V3", "2u2", L_BUCK, note="DCDC1 inductor"); C("3V3", "GND", "22u", C0603)
    L("BUCK4_SW", "1V8", "2u2", L_BUCK, note="DCDC4 inductor, set to 1.80 V over I2C"); C("1V8", "GND", "22u", C0603)
    L("DISP_SW", "DISP_3V3", "2u2", L_BUCK, note="DCDC5 inductor, set to 3.3 V, switched off with the panel"); C("DISP_3V3", "GND", "22u", C0603)
    C("GNSS_VCC", "GND", "10u", C0603); C("GNSS_VIO", "GND", "1u"); C("NFC_VDD", "GND", "1u")
    C("SD_VDD", "GND", "10u", C0603); C("MIC_VDD", "GND", "1u"); C("GNSS_VBCKP", "GND", "1u", note="RTCLDO output")
    R("BAT_NTC", "GND", "10k", note="NTC on the cell, or 10k fixed if the cell has none")
    P.append(Part(cnt("SW"), "Switch", "SW_Push", "power / ship", {"1": "SHPHLD", "2": "GND"}, SW_SIDE, sh))
    P.append(Part("BT1", "Device", "Battery_Cell", "Li-Po 1S flat pouch ~300 mAh + PCM", {"1": "VBAT", "2": "GND"}, JST_SH2, sh,
                  note="Square-case flat pouch, about 30 x 24 x 3.0 mm, sitting in the bottom pocket. Not a curved tonneau cell. ~300 mAh at ~0.14 mAh/mm3."))
    FB("3V3", "3V3A", "600R@100MHz", note="quiet analog rail for PPG/EDA/temperature"); C("3V3A", "GND", "10u", C0603); C("3V3A", "GND", "100n")
    FB("VBAT", "VLED", "600R@100MHz", note="LED driver supply straight from the cell"); C("VLED", "GND", "22u", C0603)

    # ---- Peripherals sheet: RTC, haptics, storage, IMU ----------------------------------------
    sh = "periph"
    C, R, L, FB = passives(P, cnt, sh)
    P.append(part_by_names("U9", "Timer_RTC", "RV-3028-C7", "RV-3028-C7", {
        "CLKOUT": "RTC_CLKOUT", "~{INT}": "SHARED_INT", "SCL": "SCL", "SDA": "SDA",
        "VSS": "GND", "VBACKUP": "RTC_BACKUP", "VDD": "3V3", "EVI": "TAMPER"}, sheet=sh,
        note="Replaces the PCF8563T and its crystal. CLKOUT is 32.768 kHz into GPIO15 for BLE light sleep. INT is open-drain on SHARED_INT. EVI timestamps a case-back tamper."))
    R("RTC_BACKUP", "GND", "10k", note="backup switchover unused; datasheet says tie VBACKUP to VSS through 10k")
    C("3V3", "GND", "100n", note="RV-3028 VDD")
    R("3V3", "TAMPER", "100k", note="EVI must not float")
    P.append(Part(cnt("SW"), "Switch", "SW_Push", "case tamper", {"1": "TAMPER", "2": "GND"}, SW_SIDE, sh,
                  note="closes when the case back is removed; RV-3028 EVI timestamps it"))
    P.append(part_by_names("U10", "Driver_Haptic", "DRV2605LDGS", "DRV2605L", {
        "REG": "HAP_REG", "SCL": "SCL", "SDA": "SDA", "IN/TRIG": "GND", "EN": "HAP_EN", "VDD/NC": "3V3", "OUT+": "LRA_P", "GND": "GND",
        "OUT-": "LRA_N", "VDD": "3V3"}, sheet=sh, note="EN comes from the I2C expander and is pulled down, so the driver stays in shutdown until a haptic effect."))
    R("HAP_EN", "GND", "100k", note="haptic enable idle low")
    C("HAP_REG", "GND", "1u"); C("3V3", "GND", "1u", note="DRV2605 VDD")
    P.append(Part("M1", "Motor", "Motor_DC", "LRA coin 10x3 mm", {"1": "LRA_P", "2": "LRA_N"}, PAD2, sh))
    P.append(Part("U11", "totem", "SD_NAND", "SD-NAND 4 GB (LGA-8, microSD protocol)", {
        "1": "SD_DAT2", "2": "SD_CS_DEV", "3": "SPI_MOSI", "4": "SD_VDD", "5": "SPI_SCK", "6": "GND", "7": "SPI_MISO", "8": "SD_DAT1"},
        "totem:SD_NAND_LGA8", sh,
        custom=CustomSymbol("SD_NAND", [("1", "DAT2", "bidirectional", "R"), ("2", "CD/DAT3", "bidirectional", "L"), ("3", "CMD", "bidirectional", "L"),
                                        ("4", "VDD", "power_in", "T"), ("5", "CLK", "input", "L"), ("6", "VSS", "power_in", "B"),
                                        ("7", "DAT0", "bidirectional", "R"), ("8", "DAT1", "bidirectional", "R")]),
        fields={"Footprint": "totem:SD_NAND_LGA8"},
        note="SPI mode: DAT3=CS, CMD=MOSI, DAT0=MISO. Land pattern is an 8x6 mm LGA with pads in microSD order; confirm the chosen vendor's drawing."))
    R("SD_CS", "SD_CS_DEV", "1k", note="limits back-power into the NAND when SD_VDD is off")
    R("SD_VDD", "SD_DAT2", "10k"); R("SD_VDD", "SD_DAT1", "10k"); C("SD_VDD", "GND", "100n", note="SD-NAND"); C("SD_VDD", "GND", "10u", C0603, note="SD-NAND")
    # BHI260AP pad numbers are datasheet Table 1 / Figure 1 (bottom view, pads visible).
    # VDD is 1.71-3.6 V. VDDIO is 1.71-1.89 V (absolute max 2.75 V). 3.3 V on VDDIO or on a
    # logic pin is over the absolute maximum, so the host SPI is level-shifted.
    bhi_nets = {str(i): "NC" for i in range(1, 45)}
    for n in (7, 12, 42, 28):
        bhi_nets[str(n)] = "1V8"          # VDDIO x3 and VDD
    for n in (17, 25, 26, 27, 36):
        bhi_nets[str(n)] = "GND"
    bhi_nets["1"] = "AUX_SDA"             # master-3 I2C, 1.8 V, optional magnetometer and barometer
    bhi_nets["2"] = "AUX_SCL"
    bhi_nets["3"] = "1V8"                 # HOSTBOOT high: boot from the host, no external flash
    bhi_nets["9"] = "IMU_RSTN"
    bhi_nets["10"] = "IMU_INT18"
    bhi_nets["11"] = "IMU_MOSI"
    bhi_nets["32"] = "IMU_MISO18"
    bhi_nets["33"] = "IMU_SCK"
    bhi_nets["34"] = "IMU_CS18"
    # 31, 40, 41 are RESV: do not connect (left NC)
    bhi_sides = ["L"] * 11 + ["B"] * 11 + ["R"] * 11 + ["T"] * 11
    bhi_pins = [(str(n), f"P{n}", "passive", bhi_sides[n - 1]) for n in range(1, 45)]
    P.append(Part("U12", "totem", "BHI260AP", "BHI260AP", bhi_nets, "totem:BHI260AP_LGA44", sh,
                  custom=CustomSymbol("BHI260AP", bhi_pins, description="BHI260AP LGA-44, datasheet Table 1"),
                  fields={"MPN": "BHI260AP"},
                  note="Kept instead of the BHI385: the BHI385 is 0.95 mm tall versus 0.83 mm, and its land pattern "
                       "was not available to redraw. Pad positions follow Figure 1 at 0.4 mm pitch; Figure 37's "
                       "callouts did not extract as numbers. VDDIO is 1.8 V. Master 3 is the 1.8 V aux I2C bus. "
                       "RESV pads 31/40/41 stay open."))
    C("1V8", "GND", "1u", note="BHI260AP VDDIO"); C("1V8", "GND", "100n", note="BHI260AP VDD")
    R("1V8", "IMU_RSTN", "10k", note="RESETN pull-up to VDDIO, not 3.3 V")
    # Down-shifters (3.3 V -> 1.8 V), always enabled. Outputs go only to the IMU.
    def nlsv(ref, a1, b1, a2, b2, vcca, vccb, oe, note):
        P.append(part_by_names(ref, "Logic_LevelTranslator", "NLSV2T244MU", "NLSV2T244", {
            "A1": a1, "A2": a2, "B1": b1, "B2": b2, "~{OE}": oe, "VCCA": vcca, "VCCB": vccb, "GND": "GND",
        }, sheet=sh, note=note))
    nlsv("U17", "SPI_SCK", "IMU_SCK", "SPI_MOSI", "IMU_MOSI", "3V3", "1V8", "GND",
         "SCK and MOSI down to 1.8 V. OE tied low (enabled). Outputs do not join the 3.3 V bus.")
    nlsv("U18", "IMU_CS", "IMU_CS18", "NC", "NC", "3V3", "1V8", "GND",
         "CS down to 1.8 V. Second channel left open, not tied to ground.")
    # Up-shifter for MISO. OE is active low and referenced to VCCA (1.8 V), so it
    # is driven by the already-shifted IMU_CS18, not by the 3.3 V GPIO.
    nlsv("U19", "IMU_MISO18", "SPI_MISO", "NC", "NC", "1V8", "3V3", "IMU_CS18",
         "MISO up to 3.3 V. Output is Hi-Z unless the IMU is selected.")
    nlsv("U20", "IMU_INT18", "IMU_INT", "NC", "NC", "1V8", "3V3", "GND",
         "HIRQ up to 3.3 V, always enabled. Second channel left open.")
    C("1V8", "GND", "100n", note="IMU translator VCC"); C("3V3", "GND", "100n", note="IMU translator VCC")
    R("1V8", "AUX_SDA", "4k7"); R("1V8", "AUX_SCL", "4k7")
    # VEML6035 datasheet top view: 1 GND, 2 SDA, 3 INT, 4 NC, 5 SCL, 6 VDD. 2.0 x 2.0 x 0.4 mm.
    # Address 0x29. Powered from 3.3 V so the I2C pins match the host bus.
    P.append(Part("U13", "totem", "VEML6035", "VEML6035", {
        "1": "GND", "2": "SDA", "3": "SHARED_INT", "4": "NC", "5": "SCL", "6": "3V3"}, "totem:VEML6035", sh,
        custom=CustomSymbol("VEML6035", [("1", "GND", "power_in", "B"), ("2", "SDA", "bidirectional", "L"),
                                        ("3", "INT", "open_collector", "R"), ("4", "NC", "no_connect", "R"),
                                        ("5", "SCL", "input", "L"), ("6", "VDD", "power_in", "T")],
                            description="VEML6035, datasheet pin order, 0x29"),
        fields={"MPN": "VEML6035"},
        note="Replaces the 3.0 mm VEML7700. Body is 2.0 x 2.0 x 0.4 mm. INT is open-drain onto SHARED_INT."))
    C("3V3", "GND", "100n", note="ALS")
    # Optional 1.8 V sensors on the BHI260AP master-3 bus. Footprints are population options.
    P.append(Part("U21", "totem", "BMM350", "BMM350", {
        "A1": "NC", "A2": "AUX_SDA", "A3": "AUX_SCL", "B1": "GND", "B2": "GND", "B3": "1V8",
        "C1": "1V8", "C2": "MAG_CRST", "C3": "GND"}, "totem:BMM350_WLCSP9", sh,
        custom=CustomSymbol("BMM350", [("A1", "INT", "no_connect", "L"), ("A2", "SDA", "bidirectional", "L"),
                                      ("A3", "SCL", "input", "L"), ("B1", "GND", "power_in", "B"),
                                      ("B2", "ADSEL", "input", "L"), ("B3", "VDDIO", "power_in", "T"),
                                      ("C1", "VDD", "power_in", "T"), ("C2", "CRST", "passive", "R"),
                                      ("C3", "BYPASS", "power_in", "B")],
                            description="BMM350 WLCSP-9, ADSEL low so address 0x14"),
        fields={"MPN": "BMM350"},
        note="Optional. Balls from the marking-side table, mirrored into a top-view footprint at 0.4 mm. "
             "Confirm the mirror against the mechanical drawing before stuffing. ADSEL to GND selects 0x14. BYPASS to GND."))
    C("MAG_CRST", "GND", "2u2", note="BMM350 CRST capacitor")
    C("1V8", "GND", "100n", note="BMM350")
    P.append(Part("U22", "totem", "BMP581", "BMP581", {
        "1": "1V8", "2": "AUX_SCL", "3": "GND", "4": "AUX_SDA", "5": "GND", "6": "1V8",
        "7": "NC", "8": "GND", "9": "GND", "10": "1V8"}, "totem:BMP581_LGA10", sh,
        custom=CustomSymbol("BMP581", [("1", "VDDIO", "power_in", "T"), ("2", "SCL", "input", "L"),
                                      ("3", "GND", "power_in", "B"), ("4", "SDA", "bidirectional", "L"),
                                      ("5", "SDO", "input", "R"), ("6", "CSB", "input", "R"),
                                      ("7", "INT", "no_connect", "R"), ("8", "GND", "power_in", "B"),
                                      ("9", "GND", "power_in", "B"), ("10", "VDD", "power_in", "T")],
                            description="BMP581 LGA-10, I2C address 0x46"),
        fields={"MPN": "BMP581"},
        note="Optional. SDO tied low selects address 0x46. CSB tied to VDDIO selects I2C. "
             "Pad centers are a 2.0 mm ring and must be checked against BST-BMP581-DS004 before stuffing."))
    C("1V8", "GND", "100n", note="BMP581")
    # Slow resets and enables. GPIO47 is then free for the display tearing line.
    P.append(part_by_names("U23", "Interface_Expansion", "TCA6408ARGT", "TCA6408A", {
        "~{RESET}": "3V3", "P0": "LORA_NRST", "P1": "DISP_RST", "P2": "IMU_RSTN", "P3": "HAP_EN",
        "GND": "GND", "P4": "GNSS_RST", "P5": "GNSS_EXTINT", "P6": "NC", "P7": "NC",
        "~{INT}": "NC", "SCL": "SCL", "SDA": "SDA", "V_{CCP}": "3V3", "V_{CCI}": "3V3", "ADDR": "GND", "EPAD": "GND",
    }, sheet=sh, fields={"MPN": "TCA6408ARGT"},
        note="VQFN-16, 3x3x0.8 mm. ADDR low is I2C 0x20. RESET tied high. P6 and P7 spare."))
    R("3V3", "LORA_NRST", "10k", note="LoRa reset idle-high; the radio stays on the always-on 3.3 V rail")
    R("DISP_3V3", "DISP_RST", "10k", note="display and touch reset idle-high on the display rail")
    C("3V3", "GND", "100n", note="TCA6408A")

    # ---- Display + sensor-flex connector sheet -------------------------------------------------
    sh = "conn"
    C, R, L, FB = passives(P, cnt, sh)
    disp = ["GND", "1V8", "DISP_3V3", "QSPI_CS", "QSPI_CLK", "QSPI_D0", "QSPI_D1", "QSPI_D2", "QSPI_D3", "DISP_TE", "NC",
            "SDA", "SCL", "TOUCH_INT", "DISP_RST", "GND"] + ["NC"] * 8
    P.append(Part("J1", "Connector_Generic", "Conn_01x24", "AMOLED + touch FPC (pinout per panel)",
                  {str(i + 1): n for i, n in enumerate(disp)}, FH12_24, sh,
                  note="Rev C: 2.16\" 480x480 square AMOLED (CO5300 QSPI driver, CST9220 I2C touch). Generic 24-pin "
                       "assignment -- replace with the chosen panel's actual FPC pinout. See docs/display-square-panel-selection.md"))
    C("1V8", "GND", "10u", C0603, note="display logic, shared 1.8 V buck"); C("DISP_3V3", "GND", "10u", C0603, note="display, DCDC5")
    flex = {1: "GND", 2: "GND", 3: "3V3A", 4: "3V3A", 5: "1V8", 6: "1V8", 7: "VLED", 8: "VLED", 9: "GND", 10: "GND",
            11: "SPI_SCK", 12: "SPI_MOSI", 13: "PPG_SDO", 14: "PPG_CS", 15: "SHARED_INT", 16: "PPG_GPIO1", 17: "PPG_GPIO2", 18: "NC",
            19: "SDA", 20: "SCL", 21: "NC", 22: "GND"}
    P.append(Part(cnt("TP"), "Connector", "TestPoint", "PPG GPIO1", {"1": "PPG_GPIO1"}, TP, sh,
                  note="spare flex pin to MAX86141 GPIO1, sample sync"))
    P.append(Part(cnt("TP"), "Connector", "TestPoint", "PPG GPIO2", {"1": "PPG_GPIO2"}, TP, sh,
                  note="spare flex pin to MAX86141 GPIO2, 32 kHz clock input"))
    P.append(Part("J2", "Connector_Generic", "Conn_02x20_Odd_Even", "to sensor flex (BM24-40 plug)",
                  {str(i): flex.get(i, "GND") for i in range(1, 41)}, BM24_PLUG, sh,
                  note="mates with J1 on the sensor flex; unused pins grounded for shielding"))

    # LDO outputs are already power_out pins on the AXP symbol, so they must not also
    # get a PWR_FLAG. DCDC feedback nodes and the display inductor output are passive.
    rails = {"3V3": True, "1V8": True, "VSYS": False, "3V3A": True, "VLED": True, "VBAT": True, "VBUS": True,
             "VDD_SPI": True, "VDDA": True, "DISP_3V3": True}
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
            11: "SPI_SCK", 12: "SPI_MOSI", 13: "PPG_SDO", 14: "PPG_CS", 15: "PPG_INT", 16: "PPG_GPIO1", 17: "PPG_GPIO2", 18: "NC",
            19: "SDA", 20: "SCL", 21: "NC", 22: "GND"}
    P.append(Part("J1", "Connector_Generic", "Conn_02x20_Odd_Even", "to main board (BM24-40 receptacle)",
                  {str(i): flex.get(i, "GND") for i in range(1, 41)}, BM24_RECEPT, sh))
    C("3V3A", "GND", "10u", C0603); C("1V8", "GND", "1u"); C("VLED", "GND", "22u", C0603, note="LED pulse reservoir")

    # MAX86141 ball map from the datasheet pin table (WLP-20, 2.048 x 1.848 mm, 0.4 mm pitch).
    # VDD_ANA and VDD_DIG are 1.7-2.0 V (absolute maximum 2.2 V). SCLK/SDI/CSB tolerate 3.3 V
    # (VIH is 1.4 V and the pin absolute maximum is 6 V). SDO high is only VDD, so it leaves the
    # flex as PPG_SDO and is translated on the main board. INT is open-drain and 6 V tolerant.
    # There is no reset pin. The datasheet says to short the three grounds at the part.
    afe_pins = [
        ("A1", "VLED", "power_in", "T"), ("A2", "SCLK", "input", "L"), ("A3", "SDO", "tri_state", "R"),
        ("A4", "SDI", "input", "L"), ("A5", "CSB", "input", "L"),
        ("B1", "LED3", "output", "R"), ("B2", "INT", "open_collector", "R"), ("B3", "GPIO1", "bidirectional", "R"),
        ("B4", "GPIO2", "bidirectional", "R"), ("B5", "VREF", "passive", "R"),
        ("C1", "LED2", "output", "R"), ("C2", "VDD_DIG", "power_in", "T"), ("C3", "GND_DIG", "power_in", "B"),
        ("C4", "GND_ANA", "power_in", "B"), ("C5", "PD_GND", "power_in", "B"),
        ("D1", "LED1", "output", "R"), ("D2", "VDD_ANA", "power_in", "T"), ("D3", "PGND", "power_in", "B"),
        ("D4", "PD2_IN", "input", "L"), ("D5", "PD1_IN", "input", "L"),
    ]
    P.append(Part("U1", "totem", "MAX86141", "MAX86141", {
        "A1": "VLED", "A2": "SPI_SCK", "A3": "PPG_SDO", "A4": "SPI_MOSI", "A5": "PPG_CS",
        "B1": "LED_IR_K", "B2": "PPG_INT", "B3": "PPG_GPIO1", "B4": "PPG_GPIO2", "B5": "VREF",
        "C1": "LED_R_K", "C2": "1V8", "C3": "GND", "C4": "GND", "C5": "GND",
        "D1": "LED_G_K", "D2": "1V8", "D3": "GND", "D4": "PD2_K", "D5": "PD1_K",
    }, WLP_MAX86141, sh, custom=CustomSymbol("MAX86141", afe_pins, footprint=WLP_MAX86141, description="MAX86141 WLP-20"),
        fields={"MPN": "MAX86141ENP+"},
        note="Ball names are the datasheet pin table. Supplies are 1.8 V, not 3.3 V. Confirm the A1 corner "
             "against the mechanical drawing before fab; the land pattern centers a 0.4 mm grid in the 2.05 x 1.85 mm body."))
    C("1V8", "GND", "10u", C0603, note="MAX86141 VDD_ANA/VDD_DIG, datasheet wants 10 uF plus 0.1 uF")
    C("1V8", "GND", "100n", note="MAX86141 digital/analog, short VDD_ANA to VDD_DIG at the part")
    C("VLED", "GND", "10u", C0603, note="MAX86141 VLED. Cell must stay at or above 3.1 V for the LED driver spec.")
    C("VREF", "GND", "1u", note="MAX86141 VREF, datasheet 1 uF to GND_ANA")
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
