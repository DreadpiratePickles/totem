# Layout handoff

Routing stops here. The next person finishes this board in KiCad. Do not treat the copper in the repository as fabrication-ready.

Numbers below are from `kicad-cli` on commit `49d396d` (the board that landed with the DRC-progress pass). Re-run DRC after you refill zones. A lot of the GND and 3V3 rats are plane stitches that only connect once the zones are filled.

## Stack-up and rules

Main board: 44 mm square, 5 mm corner radius, 6 copper layers, 0.8 mm finished thickness. Case target stays about 46 × 46 × 9.5 mm. The cell is the flat pouch, about 30 × 24 × 3 mm, in the bottom pocket.

| Layer | Use |
|---|---|
| F.Cu | components and short tracks |
| In1.Cu | ground pour |
| In2.Cu | signal |
| In3.Cu | signal |
| In4.Cu | 3.3 V pour |
| B.Cu | components and short tracks |

Project rules (`hardware/main-board/totem-main.kicad_pro`), which `kicad-cli` does read:

- clearance 0.10 mm
- copper to board edge 0.15 mm
- hole clearance 0.10 mm, hole to hole 0.20 mm
- minimum hole 0.20 mm, minimum track 0.10 mm
- via 0.45 mm diameter, 0.25 mm drill in the net class (annular ring minimum 0.08 mm)
- solder-mask clearance 0, solder-mask web 0 (the 0.40 mm QFN needs this)

The ESP32-S3 QFN-56 pads were narrowed from 0.20 mm to 0.18 mm so the gap on the 0.40 mm pitch is 0.22 mm. Do not restore the library pad width without raising the mask and clearance plan.

Antenna keep-outs touch the outline. Tracks may cross them so the feed can reach the antenna pad. Vias and pours may not. Wi-Fi is at 3 o'clock, GNSS at 12 o'clock, LoRa at 6 o'clock. The bottom center is the battery pocket. Do not put parts in it.

Regenerate from `hardware/gen/` if you change the netlist. The board files are generated. `python hardware/gen/build.py` rewrites them. `python tools/board_check.py` on both boards must stay green.

## DRC

Main board, errors only: **1108 violations, 340 unconnected items**.

| Type | Count |
|---|---|
| clearance | 499 |
| shorting items | 199 |
| solder-mask bridge | 199 |
| hole clearance | 109 |
| courtyard overlap | 97 |
| keep-out (vias) | 5 |

The five keep-out vias are a 3V3 via and a GNSS_EXTINT via in the GNSS keep-out, a LORA_ANT via in the LoRa keep-out, and a 1V8 via and an AUX_SDA via in the Wi-Fi keep-out. Pull those vias out of the keep-out. The feed itself can stay a track.

Sensor flex, errors only: **116 violations, 48 unconnected items** (63 mask bridges, 37 shorts, 14 clearance, 2 hole clearance). The flex PPG window is a copper keep-out that the LEDs and photodiodes sit in on purpose.

## Unfinished nets

Main board nets that still have at least one ratsnest line: 1V8, 3V3, 3V3A, AUX_SCL, BOOT, BTN2, DISP_3V3, DISP_TE, ESP_EN, FLASH_CLK, FLASH_CS, FLASH_D, FLASH_HD, FLASH_Q, FLASH_WP, GND, GNSS_TXD, IMU_CS, IMU_CS18, IMU_INT, IMU_INT18, IMU_MISO18, IMU_RSTN, IMU_SCK, LNA_IN, LORA_ANT, LORA_BUSY, LORA_DIO1, LORA_DIO2, LORA_NRST, LORA_NSS, LORA_RFC, LORA_RFI_P, LORA_RX, LORA_TX, LORA_VREG, LORA_VRPA, LRA_N, LRA_P, MAG_CRST, MIC_CLK, MIC_DATA, NFC_ANT1, NFC_ANT2, NFC_CS, NFC_F1, NFC_F2, NFC_IRQ, NFC_RFI2, NFC_RFO1, NFC_RX1, NFC_VDD, NFC_XTI, NFC_XTO, PPG_CS, PPG_GPIO1, PPG_GPIO2, PPG_MISO, PPG_SDO, QSPI_CLK, QSPI_CS, QSPI_D0, QSPI_D1, QSPI_D2, QSPI_D3, RTC_BACKUP, RTC_CLKOUT, SCL, SDA, SD_CS, SD_CS_DEV, SD_DAT1, SD_DAT2, SD_VDD, SHARED_INT, SHPHLD, SPI_MISO, SPI_MOSI, SPI_SCK, STRAP45, STRAP46, TAMPER, TCXO_OUT, TCXO_VDD, TOUCH_INT, USB_DN, USB_DP, VBAT, VBUS, VDDA, VDD_SPI, VLED, VREF, VSYS, XTAL_N, XTAL_P.

GND accounts for 141 of the 340 rats and 3V3 for 39. Refill the In1 and In4 zones before you chase those. After the fill, stitch the remaining SMD pads with short vias onto the pour. Do not route GND or 3V3 as long traces on the signal layers.

Flex nets still open: GND, 1V8, VLED, 3V3A, LED_IR_K, LED_R_K, PD2_K, PPG_CS, PPG_GPIO1, PPG_GPIO2, PPG_INT, PPG_SDO, SCL, SDA, SPI_MOSI, SPI_SCK, VREF.

## ERC waivers

`kicad-cli sch erc` reports 4 errors. Leave them unless you replace the symbols.

- VDD_SPI and VDDA power-flag symbols say the pin is not connected. The nets do have parts. This is a generator artifact.
- ST25 MISO (U7 pin 29) and the IMU translator output (U19 pin 7, B1) are both typed Output and share SPI_MISO. The translator output is Hi-Z unless the IMU chip select is low. Only one driver is enabled at a time.
- RV-3028 VBACKUP is a power input tied to ground through 10 k, which is what the datasheet requires when the backup switch is unused. KiCad reports it as not driven.

## What to route by hand

Do these before the autorouter leftovers.

1. Wi-Fi feed, on F.Cu, short and wide (0.20 to 0.30 mm). U1 pad 1 (LNA_IN) at rotation 270 points toward 3 o'clock. Series C201 2.2 pF, then L201 2.7 nH, then AE4. C202 0.5 pF shunts the antenna side to ground. These values are estimates for a Johanson 2450AT18A100-class antenna. No certified match exists.
2. LoRa 915 MHz path on the bottom. SX1262 RFO and RFI through the estimated match into U5, then the pi network (1 pF, 12 nH, 1 pF) to AE1. AE1 is a 2.4 GHz Johanson land pattern used only as a size stand-in. Replace the footprint with the real 915 MHz part before you lock the match.
3. GNSS L1. Series 10 nH from U6 RF_IN to AE2. Also an estimate. AE2 is the same 2.4 GHz stand-in.
4. NFC 13.56 MHz. Differential loop AE3 under the bezel. EMC inductors 560 nH, EMC capacitors 220 pF, series 100 pF, shunt 47 pF, RX taps 1 k and 27 pF, crystal 27.12 MHz with 12 pF loads. All estimates from the ST25 antenna note.
5. Power. DCDC1 is 3.3 V (In4 pour). DCDC4 is 1.8 V (DCDC3 is off because it stops at 1.54 V). DCDC5 is the display rail. ALDO1 GNSS VCC, ALDO2 GNSS V_IO, ALDO3 NFC, ALDO4 SD-NAND, BLDO1 the microphone. VRTC is the always-on 3.3 V backup for GNSS V_BCKP. Keep the buck switch nodes short. Decouple at the pins.
6. USB D+ and D- from the pogo pads through U2 to GPIO19 and GPIO20. Keep them together.
7. Quad flash (GPIO27-32) and the display QSPI. Short, matched length as far as the connector allows.
8. 40 MHz crystal on XTAL_P / XTAL_N with the 18 pF loads. RTC_CLKOUT is the 32.768 kHz square wave into GPIO15. Do not put a crystal on GPIO15. The RV-3028 has the crystal inside.

GPIO3 is NFC IRQ and has a 10 k pull-down. The ST25 IRQ idles low. Do not add a pull-up. GPIO45 and GPIO46 are strap pins and have pull-downs only.

## Footprints that still need a drawing

- BHI260AP (U12). Pad numbers match datasheet Table 1. Pad centers are the Figure 1 bottom view rebuilt at 0.40 mm pitch, then mirrored into the KiCad top view. Figure 37's millimetre callouts did not extract as numbers. Replace the land pattern from that drawing before fab. The BHI385 was not used. It is 0.95 mm tall against 0.83 mm, and a dimensioned land pattern was not available.
- ST25R3916-AQET is the order target (0.55 mm, active). The symbol and footprint on the board are the ST25R3911B-AQF stand-in. Confirm the AQET pin map and land pattern. Do not assume the 3911 and the 3916-AQET are the same.
- BMM350 (U21) and BMP581 (U22) are optional and should stay unstuffed until the lands match the mechanical drawings. The BMM350 is a 9-ball WLCSP at 0.40 mm from the marking-side table. The BMP581 is a 2.0 mm ring of 10 pads in datasheet pin order, not a copied land pattern. ADSEL on the BMM350 is grounded (I2C 0x14). BMP581 SDO is grounded (I2C 0x46) and CSB is tied to VDDIO.
- MAX86141 A1 is the VLED ball, the left end of row A in the bump-side-down figure. That conclusion is from the labeled row, not from a dimensioned drawing. Check it before the flex is tooled.
- VEML6035 pitch is taken as 0.65 mm on a 2.0 mm body from the datasheet top view (pin 1 GND, 2 SDA, 3 INT, 4 NC, 5 SCL, 6 VDD). Confirm against the land drawing.

## VNA

Nothing RF on this board is tuned. Plan a session on the assembled watch, with the final case and the wrist, for all four antennas:

- Wi-Fi 2.4 GHz at AE4, starting from 2.2 pF, 2.7 nH, 0.5 pF.
- LoRa 915 MHz at AE1, after the real antenna footprint replaces the 2.4 GHz stand-in.
- GNSS L1 at AE2, starting from 10 nH.
- NFC 13.56 MHz at the bezel loop, starting from the estimates above.

Until that session, leave the match values marked as estimates in `hardware/gen/design_totem.py`.
