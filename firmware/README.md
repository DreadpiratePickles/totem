# TOTEM firmware

C++20 core and desktop simulator. ESP-IDF code lives only in `device/`.

## Build and test

```sh
cd firmware
cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest --test-dir build --output-on-failure
./build/totem_sim        # opens a 480x480 SDL2 window titled "TOTEM sim" with the watch face
```

`TOTEM_TESTS` (default OFF) controls whether GoogleTest is fetched and `totem_tests` is built.

`TOTEM_RELEASE=ON` builds what a release image contains: no SimSealer, no plaintext mesh, no desktop
sim. Its test run adds `tests/release` and skips the suites that need those two.

## Running the watch-face sim

`./build/totem_sim` opens the luxe-tactical watch face (deep black field, warm-brass
accent) rendered with LVGL. It shows the time (large, centred), the active power profile
(small brass label), hours-left, and battery percent. LVGL renders RGB565 into the
`SimBoard` framebuffer via the HAL `IDisplay::flush` contract, and SDL presents that
framebuffer each frame.

Keybindings:

| Input | Action |
|---|---|
| Up / Down arrows, or mouse wheel | Crown rotate — scrolls the face vertically |
| Mouse click | Injects a touch at the cursor |
| `1` | Switch to the **Daily** power profile |
| `2` | Switch to the **Expedition** power profile |
| `3` | Switch to the **Sentinel** power profile |
| `4` | Switch to the **Sleep** power profile |
| `t` | Cycle the visible screen: watch face -> **mesh** list -> **Armory** -> **Wellness** -> **Security** -> **Capture** -> watch face |
| `i` | Inject an inbound mesh text message from the demo peer "Ada" |
| `n` | Simulate an NFC tap of the demo peer's contact card (verifies it → brass) |
| `s` | Armory: toggle one submode (tile turns brass when on), then advance to the next of the six (Watchlist, Foxhunter, FlockWatch, DroneWatch, BleSurvey, Sentinel) |
| `e` / `x` | Armory: enable all / disable all six submodes |
| `d` | Armory: inject a DJI drone BLE advertisement (shows under **Watchlist**) |
| `a` | Armory: inject an Axon bodycam BLE advertisement (**Watchlist**; warn glyph) |
| `f` | Armory: inject a Flock Wi-Fi probe request (**FlockWatch**; warn glyph) |
| `h` | Wellness: healthy burst (25 resting ticks; warms the baseline, readiness ring fills) |
| `l` | Wellness: illness burst (warms first if needed, then raised HR/temp/resp + lowered HRV; chip goes to ELEVATED) |
| `r` | Wellness: heat burst (rising HR under load; core-temp estimate + PSI climb) |
| `g` | Wellness: trigger a fall (free-fall dip then impact; red fall banner) |
| `c` | Wellness: dismiss the fall banner |
| `w` | Security: toggle wrist present/absent (Unlocked / Locked; a lock disarms any pending challenge) |
| `k` | Security: request the demo T3 action `demo.export` (arms a challenge; needs Unlocked) |
| `y` | Security: the crown-hold -- confirm the armed challenge as `Source::Local` (runs the action) |
| `z` | Security: `config.seal` -- one-way config seal (no software unseal) |
| `m` | Security: append a record to the sealed log (bumps the sealed count) |
| `o` | Capture: start a Wi-Fi 2.4 GHz capture (channel 6) |
| `b` | Capture: start a BLE advertising capture (channel 37) |
| `p` | Capture: inject one raw frame for the band of the last start (buffered only while capturing) |
| `u` | Capture: export the pcap **through the vault** -- `security.request{armory.pcap.export}` then the Local `security.confirm` (needs `w` first) |
| `j` | Capture: clear both capture buffers |
| `Esc` or `Q`, or close the window | Quit |

Pressing `1`–`4` calls `PowerService::setProfile(...)`, which publishes `power.profile`;
the `WatchFace` model updates and the brass profile label changes live.

### Armory screen

The Armory is a passive, listen-only detector. `t` (twice from the face) shows the Armory
screen: a six-tile submode toggle strip on top and a live detection feed below. It renders
`ArmoryScreenModel`, which folds `armory.submode` (tiles), `armory.detection` (feed rows,
upserted by submode + address, most recent first) and `armory.proximity` (refreshes a row's
rssi) bus events published by `ArmoryService`. The sim feeds `ArmoryService` from a
`SimScanSource` (no radio) and the seeded `SignatureDb`.

Submodes start **disabled**, so injected advertisements produce nothing until you enable
them: press `e` (enable all) or `s` (toggle one at a time), then `d` / `a` / `f` to inject.
Enabled tiles are filled brass; Camera / Bodycam detections (Axon, Flock) get a muted warn
glyph; each row shows an rssi bar. The main loop calls `ArmoryService::tick(now)` every frame.
Injected observations only appear when the scan scheduler has the matching band (BLE / Wi-Fi)
active, so allow a moment (dwell time) for the Wi-Fi `f` frame to show up.

### Wellness screen

`t` (three times from the face) shows the Wellness screen: a brass **readiness ring** (the
hero; "--" and an empty ring while the personal baseline warms up), HR / SpO2 / RESP / HRV
tiles, an **illness chip** (muted at Normal, brass at Watch, red at Elevated), a **strain**
readout (core temp in deg C marked "est." plus PSI) and a red **fall banner**. It renders
`WellnessScreenModel`, which folds the `wellness.vitals` / `.readiness` / `.illness` /
`.strain` / `.fall` bus events published by `WellnessService` into one `WellnessView`.

The sim has no body sensors: `WellnessDemo` feeds a `SimSensorSource` with scripted bursts
(keys `h`, `l`, `r`, `g`). The bursts run on a virtual clock (one step per frame, so a 25-tick
warm-up takes well under a second of wall time) and `WellnessService::tick` is driven with that
same clock. Press `h` first to warm the baseline (readiness needs ~20 resting ticks); `l`
warms automatically if you have not. Wellness is sense-only: nothing here transmits or exports.

### Security screen

`t` (four times from the face) shows the Security screen: a padlock glyph with the trust state
(brass **UNLOCKED**, warn-red **LOCKED**), an **armed-challenge card** (live countdown plus
"HOLD CROWN TO CONFIRM" over the **named action**, so the crown-hold always confirms a visible,
specific action), a **CONFIG SEALED** indicator, the **sealed record** count and the last result
(brass `committed:`, red `rejected:`). It renders `SecurityScreenModel`, which folds the
`security.trust` / `.challenge` / `.committed` / `.rejected` / `.config` / `.sealed` bus events
published by `SecurityService` into one `SecurityView`.

`SecurityService` is registered with the container and ticked every frame (`tick(now)` expires an
armed challenge past its 10 s window). Demo flow: `w` (put the watch on -> UNLOCKED), `k` (arm
`demo.export`; the card appears), `y` (crown-hold: the action runs once, printed on stdout, and the
card clears). Pressing `k` while Locked, or `y` after the window expires, shows a `rejected:` result instead;
`w` mid-challenge re-locks and silently disarms the card. `z` seals the config and `m` appends sealed-log records.

### Capture screen

`t` (five times from the face) shows the Capture screen: a state header (brass **CAPTURING** /
muted **IDLE**), the active band + channel, the buffered **frame count**, a **buffer-fill bar** (bytes
vs the 2 MB `CaptureBuffer` budget; warn-red above 90%) and an **"EXPORT: hold crown"** hint.
It renders `CaptureScreenModel`, which folds `capture.state` (`capturing`, `band`, `channel`,
`frames`, `bytes`) and `capture.exported` (`linktype`, `bytes`, `pcap`; the model keeps only that an
export happened and its size) published by `CaptureService` into one `CaptureView`.

`CaptureService` is fed by a radio-less `SimCaptureSource` and ticked every frame. Demo flow: `o`
(start Wi-Fi capture; the header goes brass), `p` a few times (frame count and bar grow), `b` then
`p` (BLE capture; the active band's buffer is shown), `j` (clear). Exporting is Tier-3: press `w`
(Unlocked), then `u`, which arms `armory.pcap.export` through the Security-Vault latch and confirms it
as the Local crown-hold; the pcap size is printed on stdout and shown on screen. Without `w` the
request is refused and nothing is exported.

### Mesh conversation list

`t` cycles to the mesh screen (face -> mesh -> armory -> wellness -> security -> capture -> face; an opaque layer over the
watch face). It renders `MeshScreenModel`, which folds the `mesh.contact` / `mesh.message` bus events published by
`MeshService` into one row per peer (name, last message body, unread count, verified flag).

- `i` encodes a real wire `Frame` and drops it into the sim radio; on the next
  `radio.pump()` it flows through `MeshService` like an over-the-air frame, creating an
  **unverified** contact (muted grey, warn glyph) and a conversation row with the body.
- `n` builds the demo peer's NFC contact card (`encodeCard`) and calls
  `MeshService::onNfcCard`, which **verifies** that contact — its row turns warm brass with
  an OK glyph.

The main loop calls `MeshService::tick(now)` and `radio.pump()` every frame, so the
send-path retransmit/failure clock runs and queued inbound frames are delivered. The crown
(arrows / wheel) scrolls whichever screen is showing.

To run headlessly (CI / no display), set `SDL_VIDEODRIVER=dummy` — the render loop runs
without opening a window.

## Targets

- `totem_core`: INTERFACE library holding the OS skeleton — `core/bus`, `core/hal`,
  `core/services`, and the pure (no-LVGL) `core/ui/watch_face` + `core/ui/tokens`. Include
  paths are rooted at `firmware/` (`#include "core/bus/bus.hpp"`). **Has no LVGL
  dependency**, so the test target links without a display.
- `totem_ui`: static library with the LVGL rendering (`core/ui/shell_lvgl.cpp`,
  `core/ui/mesh_screen_lvgl.cpp`, `core/ui/armory_screen_lvgl.cpp`, `core/ui/wellness_screen_lvgl.cpp`, `core/ui/security_screen_lvgl.cpp`, `core/ui/capture_screen_lvgl.cpp`). This is the **only** target that links `lvgl::lvgl`. The
  LVGL-free presentation models (`watch_face`, `mesh_screen_model`, `armory_screen_model`, `wellness_screen_model`, `security_screen_model`, `capture_screen_model`) live in `totem_core`.
- `totem_sim`: host executable (`app/main_sim.cpp`), links `totem_ui` (→ `totem_core` +
  LVGL) and SDL2.
- `totem_tests`: GoogleTest binary (`tests/`), links `totem_core` only (no LVGL, no
  display); registered with ctest.

## Dependencies (all permissive)

| Dependency | Version | License | How it is obtained |
|---|---|---|---|
| SDL2 | system (tested 2.32.x) | zlib | **System install via `find_package(SDL2 CONFIG)`**. macOS: `brew install sdl2`; Debian/Ubuntu: `apt install libsdl2-dev`. Not built from source. |
| GoogleTest | v1.15.2 | BSD-3 | FetchContent, pinned tag (only when `TOTEM_TESTS=ON`) |
| LVGL | v9.6.0 | MIT | FetchContent, pinned tag; linked **only** into `totem_ui` (the UI renderer) |

All pins live in `cmake/deps.cmake`. The first configure needs network access to GitHub.

### LVGL configuration

`cmake/lv_conf.h` is a deliberately minimal config (builtin stdlib, 256 KiB heap) that also
enables the Montserrat 14/20/48 fonts used by the watch-face type ramp; every other option
falls back to LVGL defaults. It is passed to LVGL through `LV_BUILD_CONF_PATH`. ThorVG, LVGL
examples and demos, and LVGL install rules are disabled. The watch face renders in RGB565
(`LV_COLOR_FORMAT_RGB565` set per-display), matching the `IDisplay::flush(const uint16_t*)`
contract; the LVGL flush callback writes into the `SimBoard` framebuffer, which SDL presents.

## Formatting

`.clang-format` (Google-based, 4-space indent, 100 columns).
