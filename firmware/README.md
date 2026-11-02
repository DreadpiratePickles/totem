# TOTEM firmware (Phase 0)

C++20 host-build simulator and OS skeleton. No ESP-IDF / Espressif headers.

## Build and test

```sh
cd firmware
cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest --test-dir build --output-on-failure
./build/totem_sim        # opens an 800x480 SDL2 window titled "TOTEM sim"; close it to exit
```

`TOTEM_TESTS` (default OFF) controls whether GoogleTest is fetched and `totem_tests` is built.

## Targets

- `totem_core`: INTERFACE library holding the OS skeleton (currently header-only,
  `core/version.hpp`). Later tasks add `core/bus`, `core/hal`, `core/services`, `core/ui`
  sources to it with `target_sources()`. Include paths are rooted at `firmware/`
  (`#include "core/version.hpp"`).
- `totem_sim`: host executable (`app/main_sim.cpp`), links `totem_core` and SDL2.
- `totem_tests`: GoogleTest binary (`tests/`), links `totem_core`; registered with ctest.

## Dependencies (all permissive)

| Dependency | Version | License | How it is obtained |
|---|---|---|---|
| SDL2 | system (tested 2.32.x) | zlib | **System install via `find_package(SDL2 CONFIG)`**. macOS: `brew install sdl2`; Debian/Ubuntu: `apt install libsdl2-dev`. Not built from source. |
| GoogleTest | v1.15.2 | BSD-3 | FetchContent, pinned tag (only when `TOTEM_TESTS=ON`) |
| LVGL | v9.6.0 | MIT | FetchContent, pinned tag; linked into `totem_core` (not used for rendering until Task 9) |

All pins live in `cmake/deps.cmake`. The first configure needs network access to GitHub.

### LVGL configuration

`cmake/lv_conf.h` is a deliberately minimal config (builtin stdlib, XRGB8888 colour format,
256 KiB heap); every other option falls back to LVGL defaults. It is passed to LVGL through
`LV_BUILD_CONF_PATH`. ThorVG, LVGL examples and demos, and LVGL install rules are disabled.
Task 9 will extend it when LVGL is wired to SDL.

## Formatting

`.clang-format` (Google-based, 4-space indent, 100 columns).
