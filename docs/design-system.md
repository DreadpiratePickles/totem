# TOTEM Design System (luxe-tactical)

A deep-black AMOLED field, one restrained brass accent, legible unlit instrument typography. The
look lives in three layers; screens consume them and carry no palette literals or layout arithmetic.

Spec: [firmware-design-system-spec.md](firmware-design-system-spec.md) ·
Plan: [firmware-design-system-plan.md](firmware-design-system-plan.md)

| Layer | Files | Target | Tested |
| --- | --- | --- | --- |
| Tokens | `firmware/core/ui/tokens.hpp` | `totem_core` | contract test |
| Formatters + layout math | `core/ui/format.{hpp,cpp}`, `core/ui/layout.{hpp,cpp}` | `totem_core` | unit tests |
| LVGL components | `core/ui/components.{hpp,cpp}` | `totem_ui` (only) | sim build/run |

## Tokens (`totem::ui::tokens`, `tokens.hpp`)

Constexpr values only, no LVGL. Colours are `0xRRGGBB`; convert at the LVGL boundary with
`lv_color_hex(...)`.

- **Palette** — `kBg` (black field), `kSurface` (card fill), `kTrack` (gauge track, dividers),
  `kAccent` (warm brass, the one accent), `kWarn` (alert red, warnings only), `kTextHi` / `kTextLo` /
  `kTextMut` (primary / secondary / disabled text).
- **Dimensions** — `kScreenW` = 480, `kScreenH` = 480 (the square AMOLED panel; see `docs/display-square-panel-selection.md`).
- **Type ramp** — `kTypeDisplay` 48, `kTypeTitle` 28, `kTypeBody` 20, `kTypeLabel` 14,
  `kTypeCaption` 12 (point sizes; mapped to the nearest enabled built-in font — 14 / 20 / 48 — at the
  LVGL boundary).
- **Shape** — `kRadiusCard`, `kRadiusChip`, `kStrokeThin`, `kStrokeThick`.
- **Spacing** — `kSpaceUnit` = 8; multiply for larger gaps.
- **Semantic** — `Severity` (Neutral / Info / Caution / Alert) with `severityColor()`, and
  `categoryColor()` for armory detection categories. Use these instead of picking a colour by hand.

## Formatters + layout (LVGL-free, `core/ui`)

- `formatBytes(n)` — human-readable byte count ("900 B", "1.5 MB").
- `rssiBars(rssi, maxBars)` — dBm to a 0..maxBars signal-strength count.
- `truncateEllipsis(s, maxChars)` — cut text to a budget, appending an ellipsis.
- `gridCells(screenW, margin, gap, cols)` — equal-width `{x, w}` cells across the screen.
- `barFillPx(value, max, trackPx)` — filled pixels of a progress bar, clamped to the track.

## Components (`totem::ui`, `components.hpp`)

The only place the `lv_obj_set_style_*` sequences for these shared widgets live. Callers position
and size via `layout` helpers; factories return the created object for further placement.

| Factory | Use this for… |
| --- | --- |
| `tile(parent, x, y, w, h, active)` | a card in a grid or list; brass border marks the active one |
| `chip(parent, text, severity)` | a short status pill whose colour comes from `severityColor` |
| `readout(parent, label, value, typeRole)` | a captioned value (e.g. "BATTERY" over "87%") |
| `bar(parent, x, y, w, h, fillPx, warn)` | a progress/strength bar; brass, or red when `warn` |
| `header(parent, title)` | the title band at the top of a screen |

## Rules

1. No hex literals or magic geometry in a `*_lvgl.cpp`; use tokens, `layout`, and these factories.
2. `components.cpp` is LVGL and belongs to `totem_ui` only; `totem_core` and `totem_tests` stay
   LVGL-free.
3. Red (`kWarn`) is reserved for things that need attention now.
