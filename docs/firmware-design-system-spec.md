# TOTEM Design System — Luxe-Tactical Tokens, Formatters & Components (Feature Spec)

> Note: the canonical screen size is now **480×480 square** (see `docs/design-system.md` / `docs/display-square-panel-selection.md`); the 410×502 values below are the original design-system build and are kept as history.

**Status:** approved · **Layer:** feature spec; a cross-cutting UI consolidation over Phase 0's UI
shell and the mesh / armory / wellness / security / capture screens.
**Precedents:** the existing `core/ui/tokens.hpp` + the per-screen model/LVGL split.

Six feature cycles have each grown their own LVGL screen, and the look has held together only by
convention: every screen uses `totem::ui::tokens` *partly*, but each also carries **local magic
layout constants, a duplicated `410` screen width, a hardcoded `0x2A2A28` track colour, a
`kBudgetBytes` that duplicates `CaptureBuffer`'s default, and 7–22 hand-rolled `lv_obj_set_style`
sequences** that rebuild the same tiles/bars/readouts by hand. This cycle **formalizes the
luxe-tactical design system**: one complete token set, a tested LVGL-free formatting + layout-math
layer, a small set of reusable LVGL component factories, and a migration of the existing screens onto
them. No new product behavior — the screen **models and their tests are untouched**; this is a
consolidation that removes drift and makes the next screens cheap to build consistently.

> **Simulator-first, honestly.** The testable deliverables — the **token contract** and the
> **LVGL-free formatters + layout math** — are TDD'd in `totem_core`. The LVGL **component factories**
> and the **screen refactors** are verified by `totem_tests` staying green (models unchanged) and
> `totem_sim` building + running headless; visual fidelity is not eyeballed (noted, as throughout).

---

## 0. Scope

**In scope:**
1. **Token system** (`tokens.hpp`, LVGL-free, expanded + organized): a complete palette (bg, surface/
   track, accent/brass, warn, text hi/lo/muted), the screen dimensions (`kScreenW=410`, `kScreenH=502`),
   named **type roles** (display/title/body/label/caption), a spacing scale, corner **radii**, stroke
   widths, and a **semantic colour resolver** (severity / detection-category → a palette token). Plus a
   **token contract test** pinning the design invariants.
2. **Formatters + layout math** (`ui/format.{hpp,cpp}` + `ui/layout.{hpp,cpp}`, LVGL-free, tested): the
   error-prone math currently inline in the LVGL — `formatBytes`, `rssiBars`, `clampFraction`,
   `truncateEllipsis`, a grid calculator `gridCells(screenW, margin, gap, cols)`, and `barFillPx`.
3. **LVGL component factories** (`ui/components.{hpp,cpp}`, `totem_ui`): the recurring widgets —
   `tile`, `chip`, `readout`, `bar`, `header` — each applying tokens + the layout math, replacing the
   repeated `lv_obj_set_style` sequences.
4. **Migrate the screens** (shell, watch face, mesh, armory, wellness, security, capture) onto the
   tokens / formatters / components — removing every local colour constant, the `410` literals, the
   duplicated `kBudgetBytes`, and the hardcoded track colour.
5. A short **design-system doc** (`docs/design-system.md`) + the README screen-cycle fix.

**Out of scope — deferred (§7):** a visual theme switcher / light mode (the device is a deep-black
AMOLED instrument; one theme), animation/motion polish, a full icon set, snapshot/pixel UI testing
(needs a render harness), and any change to screen behavior or the model/event layer.

---

## 1. Architecture & placement

The three-layer split is preserved. The design system lives in two layers:
- **`totem_core` (LVGL-free, tested):** `core/ui/tokens.hpp` (expanded), `core/ui/format.{hpp,cpp}`,
  `core/ui/layout.{hpp,cpp}`. These hold every value and every geometry/formatting decision.
- **`totem_ui` (LVGL):** `core/ui/components.{hpp,cpp}` — thin factories that turn tokens + layout math
  into LVGL objects. The screen `*_lvgl.cpp` files consume the factories; they contain **no** palette
  literals or layout arithmetic after migration.

```
core/ui/tokens.hpp        expanded palette / dims / type roles / radii / stroke / semantic resolver  [core]
core/ui/format.{hpp,cpp}  formatBytes / rssiBars / clampFraction / truncateEllipsis                   [core, tested]
core/ui/layout.{hpp,cpp}  gridCells / barFillPx                                                        [core, tested]
core/ui/components.{hpp,cpp}  tile / chip / readout / bar / header (LVGL factories)                    [totem_ui]
core/ui/*_lvgl.cpp        migrated to use the above (no local colours / magic numbers)                 [totem_ui]
```

The model files (`*_screen_model.*`, `watch_face.*`) and all their tests are **unchanged**.

---

## 2. Tokens (`tokens.hpp`) — the single source of truth

Keep the existing names (`kBg`, `kAccent`, `kTextHi`, `kTextLo`, `kWarn`) for a clean diff; ADD:
```cpp
namespace totem::ui::tokens {
// Palette (0xRRGGBB)
inline constexpr uint32_t kBg      = 0x000000;  // deep black field (existing)
inline constexpr uint32_t kSurface = 0x141412;  // raised surface / card fill
inline constexpr uint32_t kTrack   = 0x2A2A28;  // gauge/arc track, dividers (was the inline 0x2A2A28)
inline constexpr uint32_t kAccent  = 0xC8A15A;  // warm brass (existing)
inline constexpr uint32_t kWarn    = 0xD0503C;  // alert red (existing)
inline constexpr uint32_t kTextHi  = 0xF2F2EF;  // primary readout (existing)
inline constexpr uint32_t kTextLo  = 0x8A8A86;  // secondary (existing)
inline constexpr uint32_t kTextMut = 0x55554F;  // muted / disabled
// Screen
inline constexpr int kScreenW = 410;
inline constexpr int kScreenH = 502;
// Type roles (point sizes; keep kSizeDisplay/Body/Label, add named roles mapping to them)
inline constexpr int kTypeDisplay = 48;  // = kSizeDisplay
inline constexpr int kTypeTitle   = 28;
inline constexpr int kTypeBody    = 20;  // = kSizeBody
inline constexpr int kTypeLabel   = 14;  // = kSizeLabel
inline constexpr int kTypeCaption = 12;
// Spacing (keep kSpaceUnit=8), radii, stroke
inline constexpr int kRadiusCard  = 12;
inline constexpr int kRadiusChip  = 8;
inline constexpr int kStrokeThin  = 2;
inline constexpr int kStrokeThick = 4;
// Semantic resolver: a severity level or a detection category maps to ONE palette token.
enum class Severity : uint8_t { Neutral, Info, Caution, Alert };   // -> kTextLo/kAccent/kAccent/kWarn (document)
uint32_t severityColor(Severity);        // constexpr-friendly free function (may live in tokens.hpp)
uint32_t categoryColor(int category);    // armory/wellness category int -> a token (surveillance=kWarn, etc.)
}
```
Keep everything `constexpr`/free-function and **LVGL-free**. The existing `kSizeDisplay/Body/Label`
names remain (aliased to the new role names) so no screen breaks mid-migration.

**Token contract test** (`tests/ui/test_tokens.cpp`, LVGL-free): pins the design invariants so a careless
edit can't silently break the system — e.g. every semantic token differs from `kBg`; `kTextHi` ≠
`kTextLo` ≠ `kTextMut`; the type ramp is strictly descending (display>title>body>label>caption);
`severityColor(Alert)==kWarn` and `severityColor(Neutral)==kTextLo`; `categoryColor` maps the
surveillance categories to `kWarn` and benign ones to a non-alert token; `kScreenW/H` are the panel size.

---

## 3. Formatters & layout math (`format.*`, `layout.*`) — LVGL-free, tested

The math currently inline in the LVGL files, extracted and pinned:
```cpp
namespace totem::ui {
std::string formatBytes(uint64_t n);          // 0->"0 B", 900->"900 B", 1536000->"1.5 MB", 2MiB->"2.0 MB"
int rssiBars(int rssi, int maxBars);          // clamp dBm [-100,-40] -> 0..maxBars (reuse the closeness idea)
double clampFraction(double v, double lo, double hi);   // or an int-percent variant; document
std::string truncateEllipsis(const std::string&, size_t maxChars);  // append "…" when cut; never past the budget
struct GridCell { int x; int w; };
std::vector<GridCell> gridCells(int screenW, int margin, int gap, int cols);  // cell x + width, cols across
int barFillPx(uint64_t value, uint64_t max, int trackPx);   // clamp [0,trackPx]; value>=max -> trackPx; max==0 -> 0
}
```
Each is deterministic and bounds-safe (empty string, zero cols, zero max, value>max, negative rssi).

**Tests** (`tests/ui/test_format.cpp`, `tests/ui/test_layout.cpp`): `formatBytes` boundaries (B/KB/MB
thresholds, rounding); `rssiBars` endpoints + clamp; `truncateEllipsis` (shorter-than-budget unchanged,
exact budget, cut appends ellipsis within budget, empty); `gridCells` (3-col and 2-col: cells fit
within screenW, equal widths, correct x with margins+gaps, cols==0 safe); `barFillPx` (0, half, full,
over-full clamps, max==0).

---

## 4. Component factories (`components.*`, totem_ui) — NOT unit-tested

Thin LVGL factories that apply tokens + layout math consistently. NOT unit-tested (verified by the sim
building + running); their geometry/formatting comes from §3 (tested), so the untested surface is just
LVGL object creation.
```cpp
namespace totem::ui {
lv_obj_t* tile(lv_obj_t* parent, int x, int y, int w, int h, bool active);   // kSurface fill, kRadiusCard, brass border when active
lv_obj_t* chip(lv_obj_t* parent, const char* text, tokens::Severity);         // pill, severityColor
lv_obj_t* readout(lv_obj_t* parent, const char* label, const char* value, int typeRole);  // label (kTextLo) over value
lv_obj_t* bar(lv_obj_t* parent, int x, int y, int w, int h, int fillPx, bool warn);        // kTrack track + kAccent/kWarn fill
lv_obj_t* header(lv_obj_t* parent, const char* title);                        // screen title band
}
```
Document that these are the ONLY place `lv_obj_set_style_*` for the shared widgets lives after migration.

---

## 5. Screen migration (no behavior change)

Migrate `shell_lvgl`, `watch_face`, `mesh/armory/wellness/security/capture *_lvgl` to tokens + the
factories + the formatters/layout. After migration each `*_lvgl.cpp`:
- references `tokens::kScreenW/kScreenH` instead of `410`/`512`/`502` literals or local `kScreenW`;
- has NO hardcoded palette hex (the `0x2A2A28` ring track → `tokens::kTrack`);
- gets `kBudgetBytes` from `CaptureBuffer`'s default (expose a public `CaptureBuffer::kDefaultMaxBytes`
  and reference it) instead of a local literal;
- builds tiles/bars/readouts/chips/headers via the §4 factories, and computes positions/fills via the
  §3 layout math, instead of inline `lv_obj_set_style` sequences and arithmetic.
The screen **models are untouched**; their unit tests must stay green. `totem_sim` builds and runs
headless after each migration.

---

## 6. Testing strategy

- **Token contract** (§2) + **formatters** (§3) + **layout math** (§3): TDD'd, LVGL-free, in `totem_tests`.
- **Components** (§4) + **screen migrations** (§5): verified by (a) every pre-existing screen-model test
  still green (the models are untouched), (b) `totem_tests` stays LVGL-free and green, (c) `totem_sim`
  builds and runs headless (`SDL_VIDEODRIVER=dummy`) without crash. Visual fidelity not eyeballed — a
  diff-level review confirms local constants/arithmetic were replaced by tokens/components/math, not
  rewritten.
- **Gate:** `cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest` all green; `totem_sim` builds + runs.

---

## 7. Deferred (explicit)

| Deferred | Why | Where |
|---|---|---|
| Light/alt theme + runtime theme switch | the device is a single deep-black instrument | not planned (tokens make it possible later) |
| Motion/animation system | out of scope for a token/structure pass | a later UI-polish cycle |
| Icon set / glyph font | needs asset pipeline | companion/asset phase |
| Snapshot / pixel-diff UI tests | needs an offscreen-render harness | a UI-testing-infra cycle |
| Any screen behavior / model change | this is a consolidation, not a feature | n/a |

---

## 8. Interfaces this spec commits to

- `tokens.hpp` — expanded palette/dims/type-roles/radii/stroke + `severityColor`/`categoryColor`; the
  existing names preserved.
- `ui::format` (formatBytes/rssiBars/clampFraction/truncateEllipsis) + `ui::layout` (gridCells/barFillPx)
  — LVGL-free, tested.
- `ui::` component factories (tile/chip/readout/bar/header) — the single home of shared widget styling.
- Migrated screens reference only tokens + factories + formatters; models + their tests unchanged.
