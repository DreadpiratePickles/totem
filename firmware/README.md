# TOTEM firmware (Phase 0)

C++20 host-build simulator and OS skeleton. No ESP-IDF / Espressif headers.

## Build and test

```sh
cd firmware
cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest --test-dir build --output-on-failure
./build/totem_sim        # opens a 410x502 SDL2 window titled "TOTEM sim" with the watch face
```

`TOTEM_TESTS` (default OFF) controls whether GoogleTest is fetched and `totem_tests` is built.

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
| `Esc` or `Q`, or close the window | Quit |

Pressing `1`–`4` calls `PowerService::setProfile(...)`, which publishes `power.profile`;
the `WatchFace` model updates and the brass profile label changes live.

To run headlessly (CI / no display), set `SDL_VIDEODRIVER=dummy` — the render loop runs
without opening a window.

## Targets

- `totem_core`: INTERFACE library holding the OS skeleton — `core/bus`, `core/hal`,
  `core/services`, and the pure (no-LVGL) `core/ui/watch_face` + `core/ui/tokens`. Include
  paths are rooted at `firmware/` (`#include "core/bus/bus.hpp"`). **Has no LVGL
  dependency**, so the test target links without a display.
- `totem_ui`: static library with the LVGL rendering (`core/ui/shell_lvgl.cpp`). This is
  the **only** target that links `lvgl::lvgl`.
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
