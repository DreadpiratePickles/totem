# WRAITH Watch — Prototype Shopping List

> **Alternative to this breakout list:** the **LilyGo T-Watch Ultra** (ESP32-S3R8) is the Phase-1
> dev board the firmware targets; its real BOM (BHI260AP IMU, MIA-M10Q GNSS, 1100 mAh, no onboard
> PPG/temp/ALS/crown → add I²C biosensor breakouts, virtual crown) is in
> `docs/hardware-bom-reconciliation.md`. Use this breakout list if you prototype without that board.

A breadboard / dev-board parts list to get the whole system working before you
commit to a custom PCB. Everything here is a **breakout board with headers or a
Qwiic/STEMMA QT connector**, so most of it chains together over I2C with almost
no soldering. Once the firmware works, you shrink it onto your own board with the
bare chips and integrated antennas.

> Prices are approximate USD from vendor pages checked on **2026-10-29** and will
> drift. Stock moves around, so confirm on the linked page before buying. A few
> generic items link to a vendor search instead of a fixed product ID so the link
> stays valid.

---

## 1. Brain

| Part | Why you need it | ~Price | Buy |
|---|---|---|---|
| **Adafruit ESP32-S3 Feather (4MB flash, 2MB PSRAM)** | The main MCU. Dual-core, BLE 5, 2.4GHz WiFi, and the vector instructions + PSRAM you want for on-device ML. The Feather form factor adds a built-in LiPo charger and a Qwiic port, so it powers the watch and talks to every sensor below with one cable. Get the **PSRAM** version (#5477), not the 8MB-no-PSRAM #5885. | ~$18 | [adafruit.com/product/5477](https://www.adafruit.com/product/5477) |

---

## 2. Radio (LoRa mesh)

| Part | Why you need it | ~Price | Buy |
|---|---|---|---|
| **Adafruit RFM95W LoRa Breakout, 900MHz** | The easy prototyping path to LoRa / Meshtastic. SX1276 chip, SPI, great Adafruit libraries and Meshtastic support. Header needs soldering and **no antenna is included**. | ~$20 | [adafruit.com/product/3072](https://www.adafruit.com/product/3072) |
| **Waveshare Core1262-HF (SX1262, 850–930MHz)** — optional upgrade | The chip you actually want for the final build. SX1262 is Meshtastic's preferred radio: lower power and better sensitivity than the SX1276. Swap to this once the RFM95 proves the concept. | ~$9 | [waveshare.com Core1262-868M](https://www.waveshare.com/core1262-868m.htm) |
| **915MHz antenna (prototype)** | For now, solder a **78mm straight wire** to the breakout's antenna pad as a quarter-wave antenna, or buy a uFL 915MHz whip. The integrated no-whip antenna is the custom-PCB stage, not now. | ~$0–5 | [adafruit.com search: 900MHz antenna](https://www.adafruit.com/?q=900MHz+antenna) |

---

## 3. Display

| Part | Why you need it | ~Price | Buy |
|---|---|---|---|
| **Waveshare 1.28" Round Touch LCD (240×240, GC9A01 + CST816S)** | A round watch-shaped screen with capacitive touch. Display is 4-wire SPI, touch is I2C. Perfect for prototyping the watch UI before you pick a final AMOLED. | ~$20 | [waveshare.com 1.28 Touch LCD](https://www.waveshare.com/1.28inch-Touch-LCD.htm) |

---

## 4. Wellness sensors

| Part | Why you need it | ~Price | Buy |
|---|---|---|---|
| **SparkFun Pulse Oximeter — MAX30101 + MAX32664 (Qwiic)** | Heart rate and SpO2. The MAX30101 is the optical PPG sensor; the MAX32664 is a biometric hub that runs the algorithms and hands you finished heart-rate and blood-oxygen numbers, which saves you writing DSP from scratch. The headline wellness sensor. | ~$49 | [sparkfun.com MAX30101 + MAX32664](https://www.sparkfun.com/sparkfun-pulse-oximeter-and-heart-rate-sensor-max30101-max32664-qwiic.html) |
| **SparkFun 6DoF IMU — BMI270 (Qwiic)** | Your gyroscope plus accelerometer. This is the exact ultra-low-power Bosch part used in real fitness bands. Drives step counting, sleep tracking, wrist-raise wake, and gesture control, and its motion data is what cleans up the heart-rate signal during movement. | ~$19 | [sparkfun.com BMI270 6DoF](https://www.sparkfun.com/sparkfun-6dof-imu-breakout-bmi270-qwiic.html) |
| **Adafruit TMP117 (±0.1°C, STEMMA QT)** | Skin / body temperature for fever and sleep-temperature trends. Clinical-grade accuracy, I2C, solderless Qwiic. | ~$12 | [adafruit.com/product/4821](https://www.adafruit.com/product/4821) |
| **Adafruit BMP390 Barometric Altimeter (STEMMA QT)** | Floors climbed and elevation on walks/runs via precise pressure sensing, roughly 0.25m altitude resolution. I2C, solderless. | ~$11 | [adafruit.com/product/4816](https://www.adafruit.com/product/4816) |
| **Adafruit VEML7700 Ambient Light Sensor (STEMMA QT)** | Auto display brightness, which also saves battery. Cheap, I2C, solderless. | ~$5 | [adafruit.com/product/5378](https://www.adafruit.com/product/5378) |
| **SparkFun AD8232 Single-Lead Heart Monitor** — optional | Adds a real ECG trace. Needs a caseback electrode plus a finger tap to complete the lead. Not a medical device; wellness and experimentation only. Skip for v1 if you want to keep it simple. | ~$24 | [sparkfun.com AD8232](https://www.sparkfun.com/sparkfun-single-lead-heart-rate-monitor-ad8232.html) |

---

## 5. Power and feedback

| Part | Why you need it | ~Price | Buy |
|---|---|---|---|
| **Adafruit MAX17048 Fuel Gauge (STEMMA QT)** | Accurate battery percent-remaining instead of guessing from raw voltage. I2C, solderless. | ~$6 | [adafruit.com/product/5580](https://www.adafruit.com/product/5580) |
| **Adafruit DRV2605L Haptic Driver** | Drives a vibration motor for silent alerts, taps, and Morse-style notifications. I2C. | ~$8 | [adafruit.com/product/2305](https://www.adafruit.com/product/2305) |
| **Vibration motor / LRA** | The actuator the DRV2605L drives. An LRA gives the crispest watch-style tap. | ~$2–5 | [adafruit.com search: vibration motor](https://www.adafruit.com/?q=vibration+motor) |
| **LiPo battery, 3.7V ~400–500mAh, JST-PH** | Powers the watch. The Feather charges it over USB-C on its own, so you do not need a separate charger IC at the prototype stage. | ~$8 | [adafruit.com search: 500mAh lithium polymer](https://www.adafruit.com/?q=lithium+ion+polymer+500mAh) |

*(The TI BQ25120A wearable PMIC from the earlier design notes is a custom-PCB
part. At prototype stage the Feather's onboard charger plus the MAX17048 gauge
cover it, so it is intentionally left off this list.)*

---

## 6. Storage and clock (microSD)

| Part | Why you need it | ~Price | Buy |
|---|---|---|---|
| **Adafruit Adalogger FeatherWing (microSD + RTC)** | Adds a microSD slot and a battery-backed real-time clock, and it stacks straight onto the Feather with no breadboard wiring. The SD card logs health history, GPS tracks, and mesh message history offline, and holds UI assets and map tiles. The RTC is a bonus a watch wants anyway: it keeps accurate time through sleep and resets. microSD uses the SPI bus plus one CS pin; the RTC is I2C. Needs a **CR1220 coin cell** for the RTC backup. | ~$12 | [learn.adafruit.com Adalogger FeatherWing (SKU 2922)](https://learn.adafruit.com/adafruit-adalogger-featherwing) |
| **microSD card, 8–32GB** | The actual storage. A small card is plenty; larger ones can be slower to mount. | ~$8 | [adafruit.com search: microSD card](https://www.adafruit.com/?q=microSD+card) |

*(If you would rather not stack a FeatherWing, a plain Adafruit microSD SPI
breakout wires to the same SPI bus instead, but you then lose the RTC. The
Adalogger is the cleaner prototype choice.)*

---

## 7. Hookup supplies

| Part | Why you need it | ~Price | Buy |
|---|---|---|---|
| **STEMMA QT / Qwiic cables (pack)** | Daisy-chain the I2C sensors to the Feather with zero soldering. The single biggest time-saver in the list. | ~$5 | [adafruit.com search: STEMMA QT cable](https://www.adafruit.com/?q=STEMMA+QT+cable) |
| **Breadboard + jumper wires** | To wire the SPI parts (LoRa, display) that are not on the Qwiic chain. | ~$10 | [adafruit.com search: breadboard jumper](https://www.adafruit.com/?q=breadboard+jumper+wires) |
| **Soldering iron + solder** | For the RFM95 header, the LoRa antenna wire, and the motor leads. Skip if you already have one. | varies | [adafruit.com search: soldering iron](https://www.adafruit.com/?q=soldering+iron) |
| **USB-C cable** | Program and power the Feather. | ~$5 | — |

---

## 8. Later, for the custom PCB stage (not needed to prototype)

| Part | Why | Buy |
|---|---|---|
| **NanoVNA** | Tune your integrated PCB antennas on-wrist once you design the custom board. | [adafruit.com search: NanoVNA](https://www.adafruit.com/?q=NanoVNA) |

When you move from this breadboard rig to your own tiny PCB, the breakouts map to
bare chips you place yourself: BMI270 stays the BMI270, the PPG becomes a MAX30101
or MAX86141, TMP117 becomes a MAX30208, the fuel gauge stays MAX17048, and you add
the TI BQ25120A PMIC for charging + regulation. The integrated antennas replace the
RFM95 whip and the Feather's trace antenna at that point.

---

## Rough budget

Core build without the optional ECG, including the Adalogger and a microSD card:
**about $190–220**. Add the AD8232 ECG for roughly $24 more. Add the SX1262
upgrade module for about $9.

## Firmware / tooling (free)

- **Arduino IDE or PlatformIO** for development on the ESP32-S3.
- **Meshtastic firmware** for the LoRa mesh side.
- Vendor libraries: SparkFun has Arduino libraries for the MAX30101/MAX32664 hub
  and the BMI270; Adafruit has libraries for the TMP117, BMP390, VEML7700,
  MAX17048, DRV2605L, and GC9A01 display.

## Reality checks

- **Wellness-grade, not medical.** Wrist optical heart rate and SpO2 are trend
  indicators. The AD8232 and TMP117 are not medical devices. Design and describe
  the watch that way.
- **The PPG sensor needs skin contact.** On a breadboard you will hold it to a
  fingertip to test. On the real watch it goes on the caseback with a light window
  and barriers between the LEDs and the photodiode, pressed lightly against skin.
- **Antennas now vs later.** Prototype with the RFM95's wire/uFL antenna. The
  "no external antenna" goal is a custom-PCB job, handled at stage 7.
