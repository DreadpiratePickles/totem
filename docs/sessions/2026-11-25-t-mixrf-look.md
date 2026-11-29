# 2026-11-25: LilyGO T-MixRF look (no code change)

Bobby asked whether the LilyGO T-MixRF could replace some parts.

Source: the official repository README and `examples/rf_test/pin.h` (github.com/Xinyuan-LilyGO/T-MixRF), read today.
The store page returned HTTP 429, so price and stock come from search snippets and are unverified.

Facts from the README:
- RF module only, no MCU. One shared SPI bus, 3.3 V logic, 5 V input with an onboard 3.3 V supply.
- LR1121 (150-960 MHz, 1.9-2.2 GHz, 2.4-2.5 GHz), CC1101 (315/433/868/915 MHz with an SW0/SW1 band switch),
  nRF24L01 (2.4 GHz), ST25R3916 (13.56 MHz, coil not included).
- Schematic `hardware/T-MixRF V1.1.pdf`, KiCad and Altium footprints, DXF outline. Dimensions are not in the README.

Assessment given to Bobby (his decision, nothing changed in the BOM or docs):
- Overlaps Rev C on the LoRa block (SX1262 + TCXO + BGS12) and NFC (ST25R3916, same part).
- Useful as a bench module for driver bring-up; not a drop-in for the watch board (module size unknown, 5 V input,
  three RF ports plus an NFC coil on top of the open four-antenna problem).
- LR1121 in place of SX1262 is a separate chip-level question: different command set, MeshCore support not verified.

Not done: schematic and DXF not opened; store page not read.
