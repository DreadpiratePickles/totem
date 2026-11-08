# Firmware scope: retarget the UI from 410×502 to 480×480 (square)

Scope doc for moving the firmware/UI off the rectangular **410×502** panel onto the chosen
**480×480 square** AMOLED (see [`display-square-panel-selection.md`](display-square-panel-selection.md)).

> Audit basis: a read-only pass over `firmware/` on branch `feature/square-display-retarget`
> (= `origin/dalia`). Evidence state (HW-001): **compiled + host-tests** for the sim change;
> **nothing on silicon** (no ESP-IDF display/touch driver exists — that is a separate Track-B job).

## Verdict: SMALL

The sim/UI retarget is a **constants change plus a few cosmetic touch-ups**, not a redesign. Three
things make it small:

1. **The layout is parametric.** `core/ui/layout.cpp` `gridCells(screenW, margin, gap, cols)` and
   `barFillPx()` take the width as a parameter and hold no screen constant; screens either use
   `lv_pct(100)` (Armory, Wellness, Mesh) or compute from `tk::kScreenW/H` (Capture, Security).
2. **There is no tonneau/portrait assumption in firmware.** The tonneau was only the physical case
   aperture; the firmware has always treated the display as a plain rectangle. No masking, no
   rotation, no aspect branch exists (grep for rotation finds only `lv_arc_set_rotation` on the rings).
3. **The target is a true square, not round.** A round 466×466 would clip the `TOP_MID` battery label
   and the x=16 tile column and push this to MEDIUM. 480×480 square avoids that. 480×480 gives *more*
   vertical slack than the old 502-tall panel on every screen.

## Files that MUST change (firmware sim) — the core retarget

| File | Line(s) | Now | Change |
|---|---|---|---|
| `firmware/core/ui/tokens.hpp` | 29–31 | `kScreenW = 410`, `kScreenH = 502` (+comment) | → `480`, `480`; comment "480×480 square AMOLED" |
| `firmware/boards/sim/sim_board.hpp` | 14–15 | `kWidth = 410`, `kHeight = 502` | → `480`, `480`; **add a `static_assert` tying these to `ui::tokens::kScreenW/H`** (they are duplicate literals today with nothing linking them — the #1 trap) |
| `firmware/tests/ui/test_tokens.cpp` | 46–47 | `EXPECT_EQ(kScreenW,410)`, `…H,502)` | → `480`, `480` |

That is the whole mandatory set. `SimBoard::kWidth` drives the framebuffer (`sim_board.cpp:8`), flush
clipping (`sim_board.cpp:20`), the SDL window/texture (`app/main_sim.cpp`), and LVGL's display size
(`shell_lvgl.cpp:44-47`); `tk::kScreenW` drives the layouts and the draw buffer. Both must move together
— hence the `static_assert`.

## Files that SHOULD change (comments / docs; no behaviour)

| File | Line | Change |
|---|---|---|
| `firmware/core/ui/shell_lvgl.cpp` | 53 | comment "the 410 px AMOLED" → "480 px square AMOLED" |
| `firmware/README.md` | 10 | "opens a 410×502 SDL2 window" → "480×480" |
| `README.md` (repo root) | 58 | locked-table display row → square panel (done in the locked-table update) |
| `docs/pcb-rev-c-bom.md` | 27 | display row → 480×480 square (done in the locked-table update) |
| `docs/firmware-hardware-feasibility.md` | 40, 74, 90 | 410×502 → 480×480; framebuffer 450 KiB; also fixes the pre-existing "~412 KiB" unit slip (it was 402 KiB) |

## The draw buffer resizes itself — no manual change

`shell_lvgl.cpp:55` `kMaxWidth = tk::kScreenW` sizes the static partial-render band
(`kMaxWidth * kBandRows(120) * 2`). It follows the token automatically. Memory:

| Item | 410×502 | 480×480 | Δ |
|---|---|---|---|
| SimBoard full framebuffer | 411,640 B (~402 KiB) | **460,800 B (450 KiB)** | +12% |
| LVGL partial band buffer (120 rows) | 98,400 B | 115,200 B | +17 KiB |
| Pixels per full flush | 205,820 | 230,400 | +12% |

450 KiB framebuffer + 256 KiB LVGL heap fit the ESP32-S3R8's 8 MB PSRAM comfortably. Internal SRAM
(~512 KB) stays the real pressure point and is unaffected by this change. On silicon the QSPI flush
cost rises ~12% with the pixel count — the 410×502 frame rate was already the #1 unmeasured unknown;
measure it on the 2.16″ board during bring-up.

## No golden coordinates break

`tests/ui/test_layout.cpp` passes **`410` as an explicit input** to `gridCells` and asserts only
*structural* invariants (equal widths, constant stride `w+gap`, right edge ≤ `410-16`). Because
`gridCells` reads no screen constant, those tests pass unchanged. The only test with a panel-tied
literal is `test_tokens.cpp:46-47`. The watch face (`shell_lvgl.cpp:74-84`) is centre/top-anchored
with no 410/502 numbers — nothing to rework. For reference, the auto-computed 480-wide grid is:
2-col w=220 (x 16,244) · 3-col w=144 (x 16,168,320) · 4-col w=106 (x 16,130,244,358).

## Cosmetic re-tunes (optional, visual only — do in the sim)

All screens fit 480×480 with slack (tightest is **Security**, ~27 px → more at 480 than at 466). Worth
an eye in the SDL sim, none blocking:
- `capture_screen_lvgl.cpp:42` `kBarW = 340` — still centred; side margins grow to 70 px. Could make
  `kBarW` parametric.
- `security_screen_lvgl.cpp:43` trailing `// 370` comment goes stale (value is computed).
- Face/Wellness/Mesh are `lv_pct`/centred — fine as-is.

## Found while auditing — NOT fixed here (out of scope, rulebook Coding Rule 1)

**Pre-existing Armory overlap, unrelated to the retarget.** In `armory_screen_lvgl.cpp`, tile row 2 sits
at y 152–192 (`:72-73,:79`) while the feed starts at `top = kSpaceUnit*20 = 160` (`:137`) and the
"no detections" label is at y=160 (`:92`); tile 6 (row 2, col 0) appears to overlap the first feed row
at **both** 410 and 466/480 widths. Derived from static arithmetic only — confirm in the sim. Logged as
a follow-up, left untouched to keep this change clean.

## Also-touches (web companion) — follow-up, deliberately NOT in this change

The web face-editor mirrors the layout but is a **separate Node test suite** with its own goldens. These
stay at 410 for now so the 37 web tests and the host tests both stay green; retarget them in a dedicated
web change (and decide whether the editor should hardcode 480 or support multiple panel sizes):
- `web/codec/face_config.js:44` default `screenW = 410`
- `firmware/tools/export_web_fixtures.cpp:129` grid cases `{410,…}` → regenerate `web/fixtures/layout.json`
- `web/test/face_config.test.js` passes explicit `410` args (would stay valid; they are explicit inputs)

## Build + test (host, the oracle)

```sh
cd firmware
cmake -B build -DTOTEM_TESTS=ON        # first configure; fetches LVGL/Monocypher/googletest (network), needs SDL2
cmake --build build --target totem_tests
./build/tests/totem_tests              # or: ctest --test-dir build --output-on-failure
```

Not a loop (HW-019): one constant change with a single host-test oracle, <4 rounds → **single pass**,
verified once. Nothing here flashes or runs on silicon.

## Effort summary

| Item | Size |
|---|---|
| Mandatory sim retarget (3 files + static_assert) | **SMALL** (~30 min incl. build/test) |
| Firmware/docs comment + locked-table updates | SMALL |
| Optional cosmetic re-tunes (visual pass in sim) | SMALL, optional |
| Web-companion retarget | SMALL, **separate change** |
| ESP-IDF CO5300/CST9220 drivers + measure frame rate | **separate Track-B job** (does not exist yet) |
