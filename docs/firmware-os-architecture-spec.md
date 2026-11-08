# TOTEM Firmware — Platform Architecture Spec (Spec #1)

*Date: 2026-11-02. Status: design, approved in brainstorming; pending written-spec review.*
*This is the **platform** spec. It defines the OS core, the hardware abstraction, the
service/command bus, the power model, the UI shell, the security/update path, the
build targets, and the phased roadmap. Each **feature group** (mesh, wellness, Armory,
security-vault) gets its **own** spec that builds on this one. No feature is fully
specified here; the point of this document is the foundation they all stand on.*

> **Scope boundary — EMG is deferred.** Every surface-EMG / neuromotor feature from the
> research corpus is **out of scope** for this firmware and for every near-term feature
> spec. The sEMG interface "still needs to be researched and turned into a real system."
> This spec's job is to leave a clean seam (an input-source plugin interface + the
> Ferrum command bus) so that when the EMG band is real, it drops in **without a
> rewrite**. Where a feature in the research depended on EMG, its non-EMG half is kept
> and the EMG half is marked `[EMG-later]`.

---

## 0. Decisions locked (brainstorming)

| Area | Decision | Consequence |
|---|---|---|
| Audience | **Open-source project** | Clean board abstraction, reproducible builds, documented licensing, contributor-friendly simulator. |
| First-class target | **Desktop simulator** (LVGL + SDL, fake HAL) | UI and services run on macOS/Linux with no hardware; contributors without a watch can work. |
| Dev hardware | **LilyGO T-Watch Ultra** (Stage 0) | Nearly the same silicon as the target; real bring-up months before the custom board. |
| Target hardware | **TOTEM Rev C** custom board (square case, 480×480 panel) | Target of record; built after the platform is proven on sim + T-Watch Ultra. |
| MCU | **Bare ESP32-S3R8** — 8 MB **octal** PSRAM, 16 MB external flash (Rev C) | More RAM than the Rev B `-N4R2`; dual OTA slots; octal PSRAM costs GPIO33–37 (pin rework). |
| Input | **Rotary crown + touch** | Crown encoder (AS5600-class) + push; the push is the Ferrum hardware-latch for dangerous actions. |
| Battery stance | **Mode-based; flag a bigger cell for Rev C** | Firmware hits ~2 days in *Daily* mode on 400 mAh via power profiles; spec recommends Rev C weigh a larger cell. |
| Companion | **Web companion** (Web BLE / WebSerial) + reuse ANCS/Gadgetbridge | No app store; open-source friendly; settings, face editor, log decrypt, flashing. |
| RF tools | **Detect + authorized self-test**, on-wrist gated | Passive detectors always on; active self-test behind the crown-hold latch + logged authorization. |
| Look & feel | **Luxe-tactical / instrument** | Deep-black AMOLED, instrument gauges, fine mono + display face, restrained motion, design tokens. |
| Extensibility | **Service bus + plugins; scripting later** | Native C++ modules for v1; a scripting/app layer (Lua/Berry/WASM) and the EMG band register behind stable interfaces later. |
| Mesh + license | **MeshCore (MIT) primary + RNode-modem for Reticulum** | On-watch mesh stays license-clean; phone-side Reticulum/LXMF rides the watch radio in RNode mode. Not on the Meshtastic network. |
| Firmware base | **Standalone ESP-IDF v6.1** (C++) + LVGL 9.6 + NimBLE | No "LTS" exists; v6.1 is In Service. Borrow architecture from avocatOS / AmoledOS (same panel/stack). |

---

## 1. Hardware baseline & Rev C deltas

### 1.1 Compute
- **Rev C MCU:** bare **ESP32-S3R8** (dual-core Xtensa LX7 @ 240 MHz, 512 KB SRAM, 8 MB
  octal PSRAM @ 3.3 V, 16 MB external QSPI flash). 8 MB octal is the sweet spot: the
  16 MB/1.8 V parts force a 1.8 V domain and higher sleep draw for no real gain; a second
  application MCU is unnecessary because the **ULP-RISC-V** core + the **BHI260AP** sensor
  hub handle always-on sensing while the main cores sleep.
- **Stage-0 note:** the T-Watch Ultra ships a bare S3 with **8 MB *quad* PSRAM** and an
  **AXP2101** PMIC — *not* octal and *not* the nPM1300. Power tuning on the dev watch will
  **not** transfer 1:1 to Rev C (different PMIC); treat Stage 0 as logic/UX bring-up, not
  power validation.

### 1.2 Rev C pin-map & component deltas (go into the Rev C PCB spec, not this one; firmware assumes them)
- **Octal PSRAM consumes GPIO33–37.** Rev B put PDM mic CLK/DATA, `PMIC_INT`, `AFE_INT`,
  `AFE_CS` there. These must move. **Deep-sleep wake (EXT0/EXT1) only works on GPIO0–21**,
  so `PMIC_INT` and `IMU_INT` must land in that range (or be OR-ed into `RTC_INT`).
- **Add a rotary crown:** magnetic encoder (AS5600-class, I²C) + momentary push switch on a
  GPIO0–21 pin (must be deep-sleep-wake-capable).
- **Add back two sensors Rev B dropped:** ambient-light sensor (VEML7700) for AOD
  auto-dimming; barometer — route it through the **BHI260AP `_BMP390` firmware image** so the
  sensor hub reads it for free (no host wake).
- **Magnetometer:** there is **no stock BHI260AP+BMM350 image**. Options for the Rev C
  spec (not decided here): (a) hang a BMM350/BMM150 on the ESP32 I²C bus read by the host,
  (b) use the Bosch `_aux_BMM150` image with a BMM150, or (c) ship without a stationary
  compass in v1 and rely on GNSS-course heading. Firmware abstracts "heading" so any choice
  works.
- **Display:** **CO5300** QSPI AMOLED (480×480 square, 2.16"; see
  `docs/display-square-panel-selection.md`). SH8601 is not the chosen driver. Touch: CST9220 (I²C;
  driver port needed).
- **PMIC (Rev C):** nPM1300 as in Rev B; ZSWatch uses the same part and is a reference.
- **Battery:** 400 mAh baseline. **Spec recommendation:** Rev C should evaluate a larger cell;
  comfortable 2-day always-on is tight at 400 mAh even with aggressive power management.

### 1.3 Peripheral inventory the firmware HAL must cover
SX1262 LoRa (+TCXO, RF switch); u-blox M10 GNSS; ST25R3916 NFC (reader + Type-4A card
emulation, no secure element); BHI260AP IMU/sensor-hub; DRV2605L LRA haptics; SD-NAND;
PDM mic; PPG/EDA/skin+ambient-temp/heat-flux on the caseback flex (exact AFEs per the
sensor-flex spec: MAX86141 + MAX30001G/AD5940 + dual TMP117 + gSKIN-XM/ADS1220); VEML7700;
crown encoder; pushers; USB (pogo); PMIC; RTC.

---

## 2. System architecture

### 2.1 Three layers
```
┌──────────────────────────────────────────────────────────────┐
│  UI shell (LVGL 9.6)  ·  watch faces · tiles · detail screens │   presentation
├──────────────────────────────────────────────────────────────┤
│  Services on the Ferrum bus:                                 │
│   Power · Sensor · Mesh · Ui · Security · Storage · Armory ·  │   application
│   Input · Comms(BLE/NFC/GNSS)                                │
├──────────────────────────────────────────────────────────────┤
│  HAL / board layer — every peripheral behind a C++ interface │   hardware
│   boards: sim · twatch_ultra · totem_revc                    │   abstraction
└──────────────────────────────────────────────────────────────┘
```
No service knows a real chip from a simulated one; a board is a **compile-time** selection.

### 2.2 Core partition (FreeRTOS, two Xtensa cores + ULP)
- **Core 0 — RF & links:** radio arbiter (SX1262), MeshCore stack, NimBLE (GATT server +
  ANCS client), Wi-Fi (Armory sentinel only), GNSS parsing, NFC.
- **Core 1 — experience:** LVGL UI @ throttled refresh, sensor fusion, Power/profile manager,
  the Ferrum decision/arbiter, Storage.
- **ULP-RISC-V + BHI260AP:** always-on motion/step/wrist-tilt gating and wake; main cores
  sleep between events.

### 2.3 Build targets (one codebase)
- `sim` — desktop (CMake/SDL + LVGL). Fake HAL replays canned sensor/mesh data. CI builds and
  screenshot-tests the UI. **This is where "beautiful" is won first.**
- `twatch_ultra` — ESP-IDF, LilyGO board, Stage 0.
- `totem_revc` — ESP-IDF, custom board, target of record.

---

## 3. OS core

### 3.1 HAL / board layer
- Each peripheral is a pure-virtual C++ interface (`IRadio`, `IDisplay`, `IImu`, `IPpg`,
  `IHaptics`, `IPmic`, `IStorage`, `IGnss`, `INfc`, `ICrown`, `IMic`, `ILight`, `ITouch`).
- A `board/<target>/` directory provides concrete implementations and a `board_init()` that
  wires them into the service container.
- Reference implementations to study (same panel/stack, do **not** vendor wholesale):
  **avocatOS** (ESP-IDF 6 + LVGL 9.5 on the identical 410×502 CO5300 Waveshare board, with
  ANCS/AMS/CTS) and **AmoledOS** (ESP-IDF + LVGL 9, SD-loaded modules, Lua).

### 3.2 The Ferrum bus (the nervous system)
The research's external AI-to-MCU protocol becomes the watch's **internal** message bus, so
there is one mental model from a button press to an off-grid command.
- **Primitives:** typed pub/sub **events** (topics) and typed request/response **commands**
  (`FerrumCommand`), each tagged with a **capability tier (0–3)**.
- **Same schema, three wire forms:** in-process structs on the watch; **CBOR** over BLE and
  LoRa; **newline JSON** over USB-CDC (keeps `think2watch` v1 compatibility).
- **Arbiter (`ferrum_d`):** capability ACL, token-bucket rate limiting, replay nonce + HMAC on
  external transports, and the **2-phase-commit** for Tier-3 actions (§6.3).
- **Schema source of truth:** one CDDL/struct definition generates the on-watch types and the
  companion/`think2watch` bindings. (PortNum for the LoRa transport, if a Meshtastic-interop
  bridge is ever added, is **PRIVATE_APP = 256** — note the report's "260" was wrong. MeshCore
  has its own addressing; this is only relevant to an optional interop adapter.)

### 3.3 Services
Each is a FreeRTOS task that registers on the bus and exposes a typed interface. v1 services:
`PowerService`, `SensorService`, `MeshService`, `CommsService` (BLE/NFC/GNSS), `UiService`,
`SecurityService`, `StorageService`, `ArmoryService`, `InputService`. Services never call each
other directly — only through bus events/commands — so any one can be tested with a fake bus.

### 3.4 Power & profile manager
- **Named profiles:** **Daily · Expedition · Sentinel · Sleep.** Each profile is a table of
  knobs: AOD brightness/refresh, sensor sample rates, mesh RX duty (Wake-on-CAD vs
  continuous), Armory posture, Wi-Fi allowed, GNSS cadence.
- **Governs** `esp_pm` automatic light sleep; coordinates which peripherals may hold the
  system awake.
- **Predicted hours-left** per active profile, surfaced in the UI (coulomb-counter + a running
  per-service energy model).
- **AOD strategy (borrowed from InfiniTime):** throttle LVGL refresh to ~250 ms, reduced color
  depth, panel idle/partial mode, PWM-dimmed emission — the documented path to ~2 days with an
  always-on face.

### 3.5 UI shell
- **LVGL 9.6** via `esp_lvgl_port`. Navigation: watch face → glanceable **tiles/glances** →
  detail screens; **crown scrolls, touch selects, swipe navigates**, long-crown = the latch.
- **Design-token system:** colors, type ramp, spacing, motion curves defined once; the
  **luxe-tactical** theme (deep-black, instrument gauges, fine monospace + a crisp display
  face, restrained motion) is one token set, swappable.
- **Render strategy decided by measurement:** octal PSRAM makes full double-buffering viable,
  but the CO5300 holds its own frame memory, so partial internal-SRAM buffers are the fallback.
  Target a smooth 30 fps interactive; AOD runs far slower by design. (No measured 480×480 QSPI
  LVGL frame rate exists yet — a bench number is a Phase-1 deliverable.)
- **Watch faces** are data-driven (a face = a layout + bound data sources) so the web companion
  can edit them and the EMG/scripting layers can add them later.

### 3.6 Input
- `InputService` fuses **crown encoder + touch + pushers** into a single UI event stream behind
  an `IInputSource` plugin interface.
- **The EMG seam:** a future EMG band registers as another `IInputSource` (gestures → UI events,
  or → `FerrumCommand`s). Voice (`esp-sr` wake word) registers the same way. Neither requires UI
  or service changes. `[EMG-later]`

---

## 4. Comms & mesh

### 4.1 Radio arbiter
The single SX1262 is owned by a `RadioArbiter` behind a mutex; everything that wants the radio
(mesh TX/RX, Armory sub-GHz spectrum, RNode modem) requests time slices through it. No feature
touches the radio directly.

### 4.2 Mesh
- **Primary on-watch stack: MeshCore (MIT).** A thin shim adapts its abstract `Radio`,
  `MillisecondClock`, `PacketManager` and Arduino `Stream` dependencies to our HAL and the
  ESP-IDF build. Keeps the firmware license-clean (MIT + ESP-IDF).
- **Reticulum via RNode-modem mode:** the watch can become a **KISS/RNode modem** so a paired
  phone/laptop runs Reticulum/RNS/**LXMF** (Sideband/NomadNet) over the watch's radio. This
  avoids shipping alpha on-watch microReticulum and the LXMF-is-separate-GPL problem, **and**
  sidesteps the Reticulum license's "no systems that can do harm / no AI-ML" clauses by keeping
  RNS off the device that hosts the Armory and AI features.
- **Mesh behind an adapter interface** (`IMeshStack`): MeshCore is the first adapter; a
  Meshtastic-wire-interop adapter or on-watch Reticulum can be added later without touching
  features. Runtime switch arbitrated by the RadioArbiter.
- **Wake-on-CAD** low-power RX lives in the power profile, not hard-coded.

### 4.3 Phone-free notifications
- **iOS:** NimBLE **ANCS** client (ESP-IDF ships an official `ble_ancs` example; +AMS +CTS)
  — zero companion app for notifications, media, time.
- **Android:** implement the **Bangle.js NUS-JSON** Gadgetbridge protocol (simplest path:
  newline JSON over Nordic UART). Note Gadgetbridge matches on an advertised name pattern
  (`Bangle.js*` etc.) — the Rev C/advertising spec must account for this to be recognized, or
  we contribute a TOTEM coordinator to Gadgetbridge.

### 4.4 NFC
`ST25R3916` reader + Type-4A card emulation (no secure element). First feature: **tap-to-trust**
key exchange (NDEF). Behind `INfc`; feature detail in the mesh feature spec.

### 4.5 Comms feature set (own spec later)
Friend radar, breadcrumbs, dead-man / fall **CASEVAC SOS** (GNSS + biometrics), **HeartChat**,
NFC tap-to-trust. Each is a `MeshService` consumer; none assumes a specific stack beyond
`IMeshStack`.

---

## 5. Wellness (own spec later)

- `SensorService` owns the fusion pipeline on Core 1; the **BHI260AP** does 24/7 motion/step/
  wrist gating while the main cores sleep.
- **Kept features:** illness early-warning radar, **thermal strain** (open USARIEM ECTemp EKF +
  heat-flux anchor + Moran PSI), apnea screener, cycle tracking, HR/HRV/SpO2/respiration, sleep
  staging, stress (EDA+HRV+temp), fall/gait from the IMU.
- **Explicitly out:** cuffless blood pressure (clinically rejected in the research — no mmHg
  claims). All framing **non-medical, personal prototype**; claim boundaries documented in the
  wellness spec.
- `[EMG-later]`: continuous neuromotor authentication. Its **gait** half may ship as a
  non-biometric "trust signal"; the sEMG half waits for the EMG system.

---

## 6. Security, privacy & updates

### 6.1 On-wrist trust & auto-lock
PPG/EDA liveness establishes "on-wrist." Removing the watch zeroizes decrypted session keys and
aborts any active Armory session within <500 ms. This is a `SecurityService` state machine other
services subscribe to.

### 6.2 Seal-only life-log
`StorageService` writes telemetry to SD-NAND **encrypted to the owner's public key**
(age/X25519 STREAM). A seized, unlocked watch still cannot reveal history older than the live RAM
buffer; decryption happens on the owner's computer via the web companion. Storage/power budget
per the context-privacy research (~0.3 GB/year compressed).

### 6.3 Ferrum 2-phase commit (prompt-injection defense)
Any **Tier-3** command arriving over BLE/USB/LoRa **never auto-executes**: the arbiter issues a
challenge + confirm-token, arms a timed window, shows a countdown, and commits **only** on a
physical **crown-hold** within the window. External transports have no software override. (The
research's sEMG confirm path is `[EMG-later]`; the crown-hold is the v1 latch.)

### 6.4 Duress
A duress PIN (or a crown chord) erases the `nvs_keys` sector (sub-50 ms) and boots a decoy
profile; sealed logs become unrecoverable noise. Irreversible — documented loudly.

### 6.5 Updates
16 MB flash → **dual OTA app slots**; signed images, anti-rollback, recovery slot. Flashing via
the **web companion** (WebSerial) or USB. Secure boot v2 + flash encryption **documented and
optional** for DIY builders (reproducible builds + published verification steps so a locked
bootloader still honors the GPLv3-style "user can run modified firmware" expectation we hold
ourselves to even on MIT code).

### 6.6 Open export
Documented open formats for all user data; no proprietary lock-in.

---

## 7. The Armory (own spec later) — detect + authorized self-test

`ArmoryService`, architecturally isolable so the repo can gate/ship it separately.
- **Tier 0 — passive, always available:** BLE tracker/stalker radar (multi-vendor DULT), Wi-Fi
  deauth-flood **alert**, rogue-NFC-field alert, ultrasonic-beacon alert, sub-GHz spectrum
  display, WiGLE-style GNSS logging. Detect-and-warn only.
- **Tier A — active self-test of equipment you own/control:** gated behind **on-wrist liveness
  + the crown-hold latch + a logged authorization record + time/duty-bounded sessions +
  auto-abort on removal.** Same latch as Ferrum Tier-3.
- **Hardware honesty (enforced in firmware):** Wi-Fi is **2.4 GHz only**; the SX1262 has **no
  ASK/OOK** (no legacy keyfob replay — TX locked to the matched 868/915 MHz band); promiscuous
  RX ≈ 95 mA so it runs only in duty-cycled Sentinel mode.

---

## 8. Simulator (first-class)

- Desktop CMake build: real UI shell + real services + a **fake HAL** that replays recorded or
  synthetic sensor/mesh/GNSS streams, with a control panel to inject events (fall, incoming
  message, tracker nearby, low battery).
- CI runs it headless for **screenshot/snapshot UI tests** and service unit tests.
- Lets contributors without hardware build faces, tune the design system, and exercise the bus.

---

## 9. Phased roadmap

- **Phase 0 — Simulator + OS skeleton.** HAL interfaces, Ferrum bus, service container, Power/
  profile manager, UI shell + design system, one beautiful watch face. Runs on desktop. *Make it
  beautiful here first.*
- **Phase 1 — T-Watch Ultra bring-up.** CO5300 display, CST9217 touch, crown (if mountable),
  MeshCore over SX1262, NimBLE + ANCS, GNSS, basic SensorService, power measurement on real
  hardware.
- **Phase 2 — Features + companion.** Full wellness, passive Armory (Tier 0), security vault +
  seal-only log + duress, web companion (settings, face editor, log decrypt, flashing),
  Gadgetbridge.
- **Phase 3 — TOTEM Rev C board bring-up.** Octal-PSRAM pin map, nPM1300 power tree, antenna
  tuning, full HAL on target silicon.
- **Phase 4+ — Active Armory self-test; scripting/app layer (Lua/Berry/WASM); the EMG band** as
  an `IInputSource`. `[EMG-later]`

**Feature specs that follow this one:** (1) Mesh & comms, (2) Wellness, (3) Armory, (4) Security/
vault/log, (5) Web companion, (6) UI/design-system. Each references this platform spec.

---

## 10. Open risks & required bench measurements

1. **Battery vs AOD on 400 mAh** — real draw unknown until Phase 1 PPK2 runs; may force the
   larger Rev C cell.
2. **480×480 QSPI LVGL frame rate** — no published number; measure on T-Watch Ultra in Phase 1.
3. **CO5300 whole-panel emission current** (full vs AOD) — unmeasured; PPK2 in Phase 1.
4. **MeshCore shim effort** — adapting Arduino `Stream`/crypto deps to ESP-IDF is real work;
   spike it in Phase 1 before committing the mesh feature spec.
5. **Stage-0 ≠ Rev C power** — AXP2101 (dev) vs nPM1300 (target); don't trust Stage-0 power.
6. **Magnetometer** — no stock BHI260AP+BMM350 image; heading approach decided in the Rev C spec.
7. **Gadgetbridge name-match** — advertising must be recognizable or we upstream a coordinator.
8. **Deep-sleep wake pins** — all wake sources must sit on GPIO0–21; verify in the Rev C pin map.

---

## 11. Licensing posture

- Firmware core: permissive (MIT-compatible) — **MeshCore (MIT)**, ESP-IDF (Apache-2.0), NimBLE
  (Apache-2.0), LVGL (MIT).
- **Avoided on-device:** Meshtastic (GPL-3, would relicense the whole firmware) and on-device
  Reticulum/LXMF (alpha + a license barring "harmful" and AI/ML use that conflicts with the
  Armory and Ferrum/AI features). Reticulum reaches users via **RNode modem** instead.
- Meta neuromotor models remain **CC-BY-NC**, research-only, and are **not** part of this
  firmware (EMG is deferred regardless).

---

## 12. Verified references (from the Nov-2026 firmware-stack check)

- ESP-IDF releases & support policy: https://github.com/espressif/esp-idf/releases ·
  https://github.com/espressif/esp-idf/blob/master/SUPPORT_POLICY.md (no LTS; v6.1 In Service)
- LVGL 9.6 / esp_lvgl_port: https://github.com/lvgl/lvgl/releases ·
  https://components.espressif.com/components/espressif/esp_lvgl_port
- CO5300 driver: https://components.espressif.com/components/espressif/esp_lcd_co5300
- MeshCore (MIT): https://github.com/meshcore-dev/MeshCore
- microReticulum (Apache-2.0, no LXMF): https://github.com/attermann/microReticulum ·
  RNode: https://github.com/markqvist/RNode_Firmware · RNS license:
  https://github.com/markqvist/Reticulum/blob/master/LICENSE
- NimBLE ANCS example: https://github.com/espressif/esp-idf/tree/v6.1/examples/bluetooth/nimble/ble_ancs
- Gadgetbridge Bangle.js protocol: https://www.espruino.com/Gadgetbridge
- Reference watch OSes: avocatOS https://github.com/AmunM9/avocatOS ·
  AmoledOS https://github.com/charliejgallo/ESP32S3_AmoledOS ·
  ZSWatch https://github.com/ZSWatch/ZSWatch · InfiniTime AOD PR
  https://github.com/InfiniTimeOrg/InfiniTime/pull/1869
- BHI2xy SensorAPI (BSD-3): https://github.com/boschsensortec/BHI2xy_SensorAPI
- ESP32-S3 datasheet (PSRAM/pins/sleep): https://documentation.espressif.com/esp32-s3_datasheet_en.pdf

*Claims from the earlier master report that did **not** survive verification — and are therefore
**not** relied on here — include: an "ESP-IDF v5.5 LTS", Meshtastic 2.8 as a stable embeddable
library, microReticulum shipping LXMF, GhostESP sharing upstream RadioLib/Meshtastic code,
PortNum 260, the SH8601 for 410×502, and a stock BHI260AP+BMM350 image.*
