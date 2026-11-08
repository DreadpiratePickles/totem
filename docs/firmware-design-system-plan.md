# TOTEM Design System Implementation Plan

> Note: the canonical screen size is now **480×480 square** (see `docs/design-system.md` / `docs/display-square-panel-selection.md`); the 410×502 values below are the original design-system build and are kept as history.

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to
> implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Formalize the luxe-tactical design system — one expanded token set, a tested LVGL-free
formatting + layout-math layer, reusable LVGL component factories — and migrate the existing six
screens onto them, with no behavior change.

**Architecture:** Values + geometry live in `totem_core` (LVGL-free, tested): `tokens.hpp`,
`format.*`, `layout.*`. LVGL component factories live in `totem_ui` (`components.*`). Screen
`*_lvgl.cpp` files consume the factories and hold no palette literals or layout arithmetic after
migration. The screen models and their unit tests are UNTOUCHED.

**Tech Stack:** C++20, host build; LVGL/SDL2 only in `totem_ui`. GoogleTest. Builds on the existing
`core/ui/tokens.hpp` and the per-screen model/LVGL split.

**Spec:** `docs/firmware-design-system-spec.md`

## Global Constraints

- C++20, host, no ESP-IDF. Namespaces: `totem::ui::tokens` (tokens), `totem::ui` (format/layout/
  components). `totem_core` stays LVGL-free: `tokens.hpp`, `format.*`, `layout.*`, and ALL screen
  MODEL files + tests must not include LVGL. LVGL only in `components.*` and the `*_lvgl.*` files.
- **No behavior change.** The screen models (`*_screen_model.*`, `watch_face.*`) and every existing
  test are unchanged; `totem_tests` must stay green throughout. Migration is a faithful mechanical
  replacement (literal→token, inline arithmetic→`gridCells`/`barFillPx`, inline style→factory), never
  a rewrite of what a screen shows.
- Existing token names (`kBg`, `kAccent`, `kWarn`, `kTextHi`, `kTextLo`, `kSizeDisplay/Body/Label`)
  are PRESERVED (add aliases, don't rename) so screens don't break mid-migration.
- Full gate (from firmware/): `cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest
  --test-dir build --output-on-failure` (all prior + new green); `totem_sim` builds + runs headless.
  Build dir `firmware/build`; `git add` new files before commit. (MeshServiceTx.NoAckRetriesThenFails
  is a known pre-existing flake; if it alone flaps, rerun isolated.)

## Review Focus

- **Token contract** → the contract test pins the invariants (type ramp strictly descending; every
  semantic token ≠ `kBg`; `severityColor(Alert)==kWarn`/`(Neutral)==kTextLo`; category→token mapping;
  `kScreenW/H`), so a careless palette edit fails a test. *(Task 1.)*
- **Formatter / layout bounds** → `formatBytes` thresholds + rounding; `truncateEllipsis` (empty,
  exact budget, cut within budget); `gridCells` (cols==0 safe, cells fit screenW, equal widths);
  `barFillPx` (0, half, full, over-full clamp, max==0). *(Task 2.)*
- **Behavior-preserving migration** → after each screen migration the screen-model tests are still
  green (models untouched), no palette hex literal remains in the migrated `*_lvgl.cpp`, and
  `totem_sim` builds + runs headless. *(Tasks 4–6.)*
- **No duplicated budget** → `capture_screen_lvgl` references `CaptureBuffer::kDefaultMaxBytes`, not a
  local `kBudgetBytes`. *(Task 6.)*
- **LVGL-free boundary** → `tokens.hpp`/`format.*`/`layout.*` + `totem_tests` never include LVGL;
  components live only in `totem_ui`. *(Tasks 1–6.)*

---

### Task 1: Expand the token system + contract test

**Files:** Modify `firmware/core/ui/tokens.hpp`; modify `firmware/tests/CMakeLists.txt`; Test
`firmware/tests/ui/test_tokens.cpp`. If `severityColor`/`categoryColor` need a `.cpp`, add
`firmware/core/ui/tokens.cpp` to `totem_core` (or keep them `inline` in the header).

**Produce:** per spec §2 — ADD `kSurface`, `kTrack` (0x2A2A28), `kTextMut`, `kScreenW=410`,
`kScreenH=502`, named type roles (`kTypeDisplay/Title/Body/Label/Caption`, with the existing
`kSizeDisplay/Body/Label` kept as aliases), `kRadiusCard/Chip`, `kStrokeThin/Thick`, `enum class
Severity`, and `uint32_t severityColor(Severity)` + `uint32_t categoryColor(int)`. Keep everything
LVGL-free; preserve all existing names.

- [ ] **Step 1: Write the failing test** — `firmware/tests/ui/test_tokens.cpp` (NO LVGL):
  assert the type ramp strictly descends (Display>Title>Body>Label>Caption); `kBg==0x000000`; every
  semantic colour (`kSurface,kTrack,kAccent,kWarn,kTextHi,kTextLo,kTextMut`) ≠ `kBg` and the three
  text tones differ; `severityColor(Severity::Alert)==kWarn`, `severityColor(Severity::Neutral)==
  kTextLo`; `categoryColor` maps the surveillance categories (Camera/Bodycam — read their int values
  from `core/armory/signature.hpp`) to `kWarn` and a benign one to a non-`kWarn` token; `kScreenW==410
  && kScreenH==502`.
- [ ] **Step 2: Run; verify it fails** — from firmware/: `cmake -B build -DTOTEM_TESTS=ON && cmake
  --build build` then `ctest --test-dir build -R Tokens`. Expected: FAIL (compile: new names).
- [ ] **Step 3: Implement** the token additions + resolvers. Document the severity/category mapping.
  CMake: add the test (and tokens.cpp if used).
- [ ] **Step 4: Run; verify it passes** — `ctest --test-dir build -R Tokens`, then full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(ui): expand design tokens + semantic resolvers + contract test"`

---

### Task 2: Formatters + layout math (LVGL-free, tested)

**Files:** Create `firmware/core/ui/format.{hpp,cpp}`, `firmware/core/ui/layout.{hpp,cpp}`; modify both
CMake lists; Tests `firmware/tests/ui/test_format.cpp`, `firmware/tests/ui/test_layout.cpp`.

**Produce:** per spec §3 — `std::string formatBytes(uint64_t)`; `int rssiBars(int rssi, int maxBars)`;
`std::string truncateEllipsis(const std::string&, size_t maxChars)`; `struct GridCell{int x;int w;}`
`std::vector<GridCell> gridCells(int screenW,int margin,int gap,int cols)`; `int barFillPx(uint64_t
value,uint64_t max,int trackPx)`. (Include `clampFraction` if you use it; document.) All deterministic
and bounds-safe.

- [ ] **Step 1: Write the failing tests** —
  `format`: `formatBytes` 0→"0 B", 900→"900 B", 1024→"1.0 KB" (or your documented threshold),
  1536000→"1.5 MB", 2*1024*1024→"2.0 MB"; `rssiBars(-100,5)==0`, `(-40,5)==5`, monotonic, clamp beyond;
  `truncateEllipsis("abc",5)=="abc"`, exact-budget unchanged, `("abcdef",4)` is 4 chars ending "…",
  `("",3)==""`.
  `layout`: `gridCells(410, margin, gap, 3)` → 3 cells, equal widths, `cells[i].x` correct with margins
  + gaps, total fits within 410; `gridCells(..., 0)` → empty, no divide-by-zero; `barFillPx(0,100,200)
  ==0`, `(50,100,200)==100`, `(100,100,200)==200`, `(150,100,200)==200` (clamp), `(5,0,200)==0` (max 0).
- [ ] **Step 2: Run; verify it fails** — from firmware/: `cmake -B build -DTOTEM_TESTS=ON && cmake
  --build build` then `ctest --test-dir build -R "Format|Layout"`. Expected: FAIL.
- [ ] **Step 3: Implement** both units (double math where needed; round at the boundary; guard cols==0,
  max==0). CMake: add both `.cpp` to `totem_core`; add both tests.
- [ ] **Step 4: Run; verify it passes** — `ctest --test-dir build -R "Format|Layout"`, then full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(ui): LVGL-free formatters + layout math (format/layout)"`

---

### Task 3: LVGL component factories + design-system doc

**Files:** Create `firmware/core/ui/components.{hpp,cpp}` (totem_ui); create `docs/design-system.md`;
modify the CMake `totem_ui` target.

**Produce:** per spec §4 — `tile/chip/readout/bar/header` factories that apply tokens (+ `layout`/
`format` where relevant) via `lv_obj_set_style_*`. These are the ONLY home of shared-widget styling.
NOT unit-tested (verified by the sim). `docs/design-system.md` documents the tokens, the formatters/
layout, and the components with a one-line usage note each.

- [ ] **Step 1: Implement** the factories in `components.cpp` and add to the `totem_ui` target; write
  `docs/design-system.md`. (No unit test — this is LVGL.)
- [ ] **Step 2: Build** — from firmware/: `cmake -B build -DTOTEM_TESTS=ON && cmake --build build` →
  `totem_ui` + `totem_sim` compile; `totem_tests` unchanged and green.
- [ ] **Step 3: Run the sim headless** — `SDL_VIDEODRIVER=dummy ./build/totem_sim` starts + exits
  cleanly (note visual not eyeballed). (No screen uses the factories yet; this just proves they compile
  + link.)
- [ ] **Step 4: Full suite** — `ctest --test-dir build --output-on-failure` green; confirm `totem_tests`
  did not gain an LVGL dependency.
- [ ] **Step 5: Commit** — `git commit -m "feat(ui): LVGL component factories (tile/chip/readout/bar/header) + design-system doc"`

---

### Task 4: Migrate shell + watch face + mesh screen

**Files:** Modify `firmware/core/ui/shell_lvgl.cpp`, `watch_face.cpp` (its LVGL render, if any; keep
the model intact), `mesh_screen_lvgl.cpp`. Possibly `tokens.hpp` only to add an alias if needed.

Migrate these three to tokens + components + formatters/layout: replace `410`/`512`/`502` literals with
`tokens::kScreenW/H` (or the documented max), replace inline tile/row/header style sequences with the
§4 factories, and any inline byte/rssi/truncate math with §3 formatters. **Behavior-preserving:** the
screen MODELS (`watch_face` model, `mesh_screen_model`) and their tests are UNCHANGED.

- [ ] **Step 1: Migrate** the three LVGL files. Do NOT touch the model files or their tests.
- [ ] **Step 2: Build + full suite** — from firmware/: `cmake -B build -DTOTEM_TESTS=ON && cmake --build
  build && ctest --test-dir build --output-on-failure` → every prior test still green (models untouched).
- [ ] **Step 3: Run the sim headless** — `SDL_VIDEODRIVER=dummy ./build/totem_sim` clean start/exit; the
  watch-face/mesh screens still render (not eyeballed; note it).
- [ ] **Step 4: Self-check the diff** — confirm no palette hex literal or raw `410/512/502` remains in the
  three files; the changes are mechanical (literal→token, inline→factory), not a rewrite.
- [ ] **Step 5: Commit** — `git commit -m "refactor(ui): migrate shell + watch face + mesh screen to the design system"`

---

### Task 5: Migrate armory + wellness screens

**Files:** Modify `firmware/core/ui/armory_screen_lvgl.cpp`, `wellness_screen_lvgl.cpp`.

Migrate both (the tile-grid screens) to tokens + components + `gridCells`/`barFillPx`: replace the
inline `410`-based tile-width arithmetic with `gridCells(tokens::kScreenW, margin, gap, cols)`; replace
the hardcoded ring-track `0x2A2A28` with `tokens::kTrack`; replace inline tile/chip/bar style sequences
with the §4 factories; category/severity colours via `tokens::categoryColor`/`severityColor`.
Behavior-preserving — models + tests unchanged.

- [ ] **Step 1: Migrate** the two LVGL files. No model/test changes.
- [ ] **Step 2: Build + full suite** — every prior test green.
- [ ] **Step 3: Run the sim headless** — clean start/exit (not eyeballed).
- [ ] **Step 4: Self-check the diff** — no palette hex literal, no raw `410`, no local `kScreenW`; tile
  geometry via `gridCells`; category colours via the resolver.
- [ ] **Step 5: Commit** — `git commit -m "refactor(ui): migrate armory + wellness screens to the design system"`

---

### Task 6: Migrate security + capture screens + de-dup budget + README

**Files:** Modify `firmware/core/ui/security_screen_lvgl.cpp`, `capture_screen_lvgl.cpp`,
`firmware/core/capture/capture_buffer.hpp` (expose `static constexpr size_t kDefaultMaxBytes`),
`firmware/README.md`.

Migrate both to tokens + components + formatters (the capture buffer-fill bar uses `barFillPx` +
`formatBytes`; the security lock/card uses tokens + factories). Expose `CaptureBuffer::kDefaultMaxBytes`
and reference it from `capture_screen_lvgl` instead of the local `kBudgetBytes` literal. Fix the
README's stale screen-cycle line to list face/mesh/armory/wellness/security/capture. Behavior-preserving.

- [ ] **Step 1: Migrate** the two LVGL files; expose `CaptureBuffer::kDefaultMaxBytes` and use it; fix
  the README screen-cycle. No model/test changes (CaptureBuffer's default value is unchanged — just named).
- [ ] **Step 2: Build + full suite** — every prior test green (CaptureBuffer tests still pass with the
  named constant).
- [ ] **Step 3: Run the sim headless** — clean start/exit (not eyeballed).
- [ ] **Step 4: Self-check the diff** — no palette hex literal / raw `410` in the two files; the capture
  bar uses `barFillPx`+`formatBytes`; `kBudgetBytes` gone (references `CaptureBuffer::kDefaultMaxBytes`).
- [ ] **Step 5: Commit** — `git commit -m "refactor(ui): migrate security + capture screens; de-dup capture budget; README fix"`

---

## Interface summary (consistency check)

- `tokens.hpp` expanded (Task 1) → used by formatters' consumers, components (Task 3), screens (4–6).
- `ui::format` + `ui::layout` (Task 2) → used by components (Task 3) + screens (4–6).
- `ui::` component factories (Task 3) → used by screen migrations (4–6).
- `CaptureBuffer::kDefaultMaxBytes` (Task 6) → referenced by the capture screen (removes the dup).
- Screen MODELS + all existing tests remain UNCHANGED across Tasks 4–6.
