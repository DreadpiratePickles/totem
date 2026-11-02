# Research brief: TOTEM sensational features, firmware language, and the Ferrum layer

You are continuing an extensive research run for TOTEM, a maker-built smartwatch. Read the repository
first: https://github.com/DreadpiratePickles/totem, branch `dalia` (pull request #1). Start with
`README.md`, `docs/rm-chassis-feasibility.md`, `docs/pcb-design-spec-revB.md` and `think2watch/README.md`;
they define the hardware, the locked decisions, and the software that already exists. Do not redo them.

## The device

ESP32-S3 (dual core, 8 MB PSRAM, Wi-Fi + BLE 5), ~2" QSPI AMOLED with capacitive touch, Richard Mille-size
tonneau case (about 50 × 40 × 16 mm), ~400 mAh. Sensors and radios: Bosch BHI260AP 6-axis IMU with an
on-sensor AI core; u-blox M10 GNSS; Semtech SX1262 LoRa (Meshtastic); ST25R3916 NFC (reader + card
emulation, no secure element); RTC; DRV2605 LRA haptics; SD-NAND local storage; PDM microphone;
multi-wavelength PPG (2× green, red, IR; heart rate, HRV, SpO2, respiration); EDA/GSR electrodes;
core body temperature from a heat-flux sensor plus skin and ambient temperature; and a wrist sEMG
neuromotor interface: today one MyoWare channel decoding 4–6 gestures into commands and two-gesture
"words" through the think2watch pipeline (System-1 fast decision via an argmax or the Laya decision
model, System-2 via an LLM for ambiguous input, every action leaving as a typed `FerrumCommand` JSON);
later a 16-channel band running Meta's open generic neuromotor models (discrete gestures, air
handwriting at ~20 wpm, continuous wrist control), with heavy models on a phone or laptop.

Identity and constraints: off-grid encrypted messaging is the core; all data stays on the device unless
the wearer shares it; no cloud, no cellular, no satellite; non-medical personal prototype built by one
person; everything must work with the phone absent, the phone may assist. Current as of November 2026.

## Research tasks (run in parallel if you can)

1. **Off-grid comms superpowers.** What Meshtastic wearables/handhelds already do; realistic LoRa range
   from a wrist chip antenna; keyboardless messaging (gesture → canned message, air-handwriting → mesh
   text, haptic Morse in and out); haptic reception research (letters/minute, error rates); friend
   radar, breadcrumbs, dead-man timers, fall-triggered SOS with GNSS position; NFC tap-to-pair key
   exchange; LoRa/GNSS power and link budgets. Baselines: Garmin inReach, Apple satellite SOS, goTenna.
2. **Physiology fusion.** Illness early warning (sensitivity, specificity, lead time from Oura/WHOOP/
   academic studies; does heat-flux core temperature beat skin temperature); stress/anxiety from EDA +
   HRV + temperature (Empatica, Fitbit Sense validation; wrist vs palm EDA); seizure detection as the
   benchmark; heat-stress and endurance from core temperature (CORE/greenTEG, military data); cycle
   tracking from temperature; sleep, respiration, apnea screening, cuffless BP claims vs validation;
   fall detection, tremor, gait; what the BHI260AP runs without the host. Flag anything needing
   regulatory clearance to claim.
3. **Neuromotor input and haptics.** Gesture vocabularies and accuracies for 1/8/16-channel wrist sEMG;
   what Meta's Nature 2025 paper and released models need and whether distilled versions fit an
   ESP32-S3 or the BHI260AP; EMG + IMU fusions; invisible micro-gestures; continuous authentication
   from EMG and gait (EER numbers); haptic alphabets, navigation cues, heartbeat sharing; on-device
   voice (ESP-SR), sound-event detection, cough/snore; Bosch BHI260AP on-sensor algorithms and SDK access.
4. **Context awareness and privacy.** Encrypted life-log on SD (storage and power for a year); pedestrian
   dead reckoning when GNSS drops; geofences; NFC without a secure element (what card emulation can and
   cannot do); ambient sound classification and noise dose on-device; phone-optional BLE notifications
   (ANCS/Gadgetbridge); watch as security key or beacon; ESP32-S3 on-device AI limits (ESP-DL, TFLite
   Micro); flash encryption, panic-wipe gestures, open data export.
5. **Market white space.** Feature matrix of Apple, Garmin, Samsung, Pixel, WHOOP, Oura, Amazfit, Huawei,
   Polar, Coros, Withings, Empatica, Meta Neural Band, Mudra Link, greenTEG CORE, Bangle.js, PineTime,
   LilyGO T-Watch Ultra and Meshtastic wearables; which sensor combinations are common, rare, absent;
   unmet demand signals (Meshtastic wishlists, crowdfunding outcomes, forum threads); regulatory and
   claim boundaries; the "luxury hacker watch" positioning (Flipper Zero and Bangle.js as analogues).
6. **Firmware language and the Ferrum layer.** Compare ESP-IDF C, C++ on Meshtastic's firmware base
   (Arduino/PlatformIO, RadioLib, LVGL), Rust on ESP32-S3 (esp-hal 1.x no_std with embassy, esp-idf-hal,
   esp-radio/esp-wifi, trouble BLE, lora-rs, display/LVGL bindings, PSRAM, SD, I2S, USB: maturity and
   gaps as of late 2026), Zephyr, NuttX, MicroPython, TinyGo. Should TOTEM be a Meshtastic variant with
   modules or a separate firmware? Can Rust components link into an ESP-IDF/PlatformIO project
   practically? Then design "Ferrum", the layer through which an AI agent talks to the microcontroller:
   survey MCP servers for microcontrollers, PycoClaw-style on-MCU agents, projects actually named
   Ferrum/FerrumOS, Meshtastic's client API, Matter-style device models; recommend transport (BLE GATT
   notifications, a Meshtastic private app port over LoRa, USB-CDC for development), schema (JSON vs
   CBOR vs protobuf vs postcard), and safety (capability allow-lists, confirmation for dangerous
   actions, rate limits, signed commands); where System-1 (Laya, ~400 M parameters, phone/laptop) and
   System-2 (LLM) live versus what runs on the watch and on the BHI260AP.

## Deliverable

One markdown report with: (a) a ranked top-20 "sensational features" table, each with what it does,
sensors used, evidence with links and numbers, the catch, effort (S/M/L), and whether it would be
first-of-kind in a shipping product; (b) a firmware recommendation with trade-offs and a concrete
toolchain; (c) a Ferrum design (transport, schema, safety semantics, a worked example of
`sos.trigger` from gesture to LoRa beacon); (d) a 90-day plan starting on the LilyGO T-Watch Ultra
dev hardware. Cite sources inline. Separate demonstrated from claimed from speculative. Never fill a
gap from memory; say what could not be verified. Save notes per task and the final report under
`research_notes/` and `reports/` in the repository.
