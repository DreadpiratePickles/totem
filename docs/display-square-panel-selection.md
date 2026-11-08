# TOTEM square-display panel selection (2026-11-08)

The owner is dropping the custom **tonneau** case (custom tooling over budget) for a **square**
case + display. This doc selects the display and is the authority for the Rev C "Display + touch"
row and the README locked table. It supersedes the rectangular **410×502** panel.

> Evidence state (HW-001): this is a **decision from vendor-page research**, not a measured part.
> No panel has been held or calipered. Every outline/case dimension below is a **declared
> placeholder** (HW-005/007) until the real 2D drawing is opened and a sample is measured.

## TL;DR

- **Chosen:** **2.16″ 480×480 CO5300 QSPI AMOLED, CST9220 I²C capacitive touch** — the *only*
  true-square (1:1) AMOLED touch panel found that fits a ~44–50 mm case.
- **Firmware target resolution:** **480 × 480**.
- **Prototype board:** **Waveshare ESP32-S3-Touch-AMOLED-2.16** (it runs ESP32-S3R8 8 MB/16 MB +
  AXP2101 — the same MCU/PMU class as TOTEM Rev C, so it doubles as a Rev-C-faithful bring-up board).
- **Bare panel for the product:** Tailorpixels **TOH216XST-01CG1** (2.16″ 480×480, active
  38.39 × 38.39 mm), quote-based.
- **Runner-up:** 1.75″ **466×466** round AMOLED (CO5300) — most common off-the-shelf part, fully
  published 24-pin FPC, but **round** active area wastes a square bezel and its ~48 mm outline eats
  almost the whole 50 mm budget.

## Why not 466×466

**Every** 466×466 AMOLED on the market (Waveshare 1.32 / 1.43 / 1.5 / 1.75″, LilyGO 1.43″,
NoseDisplay, Tailorpixels) has a **round** active area in a square pixel grid. A round panel in a
square case leaves dead corners and looks wasteful. The firmware-coupling audit independently reached
the same caution: a round/rounded panel would clip the `TOP_MID` battery label and the left-aligned
tiles and push the retarget from SMALL toward MEDIUM. A true square avoids all of that. 480×480 is the
smallest-risk square target and gives slightly *more* vertical slack than 466 would.

## Ranked candidates

Shape column: **true-square** = 1:1 square active area · **round-in-square** = circular active area in a
square grid · **rectangular**. Only the two Waveshare dev boards and the bare-panel pinouts noted were
read in full; prices and stock are vendor-page figures, **not** confirmed by purchase.

| Rank | Part / module | Size | Res + aspect | Shape | Driver | Touch (iface) | Panel iface | Vendor | Price (USD) | Availability | Source |
|---|---|---|---|---|---|---|---|---|---|---|---|
| **1** | **Waveshare ESP32-S3-Touch-AMOLED-2.16** (dev board; SKU 33969 w/ battery, 33970 "-EN" w/o) | 2.16″ | 480×480 · 1:1 | **true-square** | **CO5300** | **CST9220** (I²C) | **QSPI** | Waveshare | $29.99–31.99 | Add-to-cart; no stock count. Outline image-only (**unverified**) | waveshare.com/esp32-s3-touch-amoled-2.16.htm |
| **1b** | **Tailorpixels TOH216XST-01CG1** (bare panel for product) | 2.16″ | 480×480 · 1:1 | **true-square**; active **38.39×38.39 mm** | CO5300 | on-cell (IC not named) | QSPI/MIPI | Tailorpixels | $9–13 | Quote/volume only; MOQ, FPC, stock not listed | tailorpixels.com/product/2-16-inch-amoled-square-on-cell-touch…480x480-qspi-mipi/ |
| 2 | Waveshare ESP32-S3-Touch-AMOLED-1.75 (also -1.75C/-B/-G) | 1.75″ | 466×466 · 1:1 | round-in-square | CO5300 | CST9217 (I²C) | QSPI | Waveshare | $29.99–41.99 | Orderable; outline image-only | waveshare.com/esp32-s3-touch-amoled-1.75.htm |
| 2b | NoseDisplay ND018AMC466466-B02 (bare 1.75″ round) | 1.75″ | 466×466 · 1:1 | round-in-square; Ø43.76 mm active, outline **48.15×47.10×2.57 mm** | CO5300 | CST820B *(spec table)* / CST9217 *(desc)* — **conflict** | QSPI | NoseDisplay | $15.60 sample | MOQ 3; **24-pin FPC pinout published** | nosedisplay.com/products/amoled-1-75-inch-round-display-466x466… |
| 3 | LMA015VG001C-SN (bare module) | 1.508″ | 466×466 · 1:1 | round-in-square (probable, unverified) | CO5300 | on-cell (IC not named) | 24-pin QSPI | LCD Mall | — | — | lcd-mall.com/products_detail/1.508-_AMOLED…24PIN_QSPI… |
| 4 | Waveshare ESP32-S3-Touch-AMOLED-1.43C | 1.43″ | 466×466 · 1:1 | round-in-square | CO5300 | CST820 (I²C) | QSPI | Waveshare | $30.99–31.99 | Orderable; outline image-only | waveshare.com/esp32-s3-touch-amoled-1.43c.htm |
| 5 | LilyGO T-Display-S3-AMOLED-1.43 | 1.43″ | 466×466 · 1:1 | round-in-square | SH8601 | FT3168 (I²C, assumed) | QSPI | LilyGO | — | Board 45×45×11 mm (board, not panel) | wiki.lilygo.cc/products/t-display-series/t-display-s3-amoled-1.43/ |
| 6 | Tailorpixels TOH143XRT-01CG2 (bare 1.43″) | 1.43″ | 466×466 · 1:1 | round-in-square; active 36.35×36.35 mm | CO5300 | on-cell (IC not named) | MIPI/QSPI | Tailorpixels | $7.80–13.20 | — | tailorpixels.com/product/1-43-inch-amoled-display-on-cell-touch-466x466-mipi-qspi/ |
| 7 | Makerfabs MaTouch 1.78″ (MTEA178CH) | 1.78″ | 368×448 · ~0.82:1 | rectangular (**portrait-only**) | CO5300 | CHSC6417 (I²C) | QSPI | Makerfabs | $18.90 | In stock; "vertical direction only" | makerfabs.com/matouch-esp32-s3-amoled-with-touch-1-78-chsc6417.html |
| 8 | Waveshare -2.41 / LilyGO T4-S3 class | 2.41″ | 600×450 · 4:3 | rectangular | RM690B0 (T4-S3, snippet only) | — | SPI | Waveshare/LilyGO | $49.99–53.99 | Case fit not checked | wiki.lilygo.cc/products/t4-series/t4-s3/ |
| Ref | Waveshare ESP32-S3-Touch-AMOLED-**2.06** (**the current 410×502 class**) | 2.06″ | 410×502 · ~0.82:1 | rectangular | CO5300 | FT3168 (I²C) | QSPI | Waveshare | $29.99–31.99 | Orderable; watch-style case + straps | waveshare.com/esp32-s3-touch-amoled-2.06.htm |

> **Naming correction (traceability):** TOTEM's README/docs call the current panel "~2.0″ 410×502";
> the hand-off brief called it "1.75″ 410×502". Both the vendor landscape and the bring-up board
> (LilyGO T-Watch Ultra) confirm 410×502 is a **~2.0–2.06″** CO5300 panel, **not** 1.75″. The 1.75″
> AMOLEDs are all 466×466 **round**. The "1.75″" label was an error.

## Locked decision (Rev C display) — HW-006

| Item | Locked value | Source / state |
|---|---|---|
| Panel type | AMOLED, **true-square 1:1** | decision |
| Resolution | **480 × 480** | CONFIRMED (vendor spec) |
| Diagonal | 2.16″ | CONFIRMED (vendor spec) |
| Driver IC | **CO5300**, QSPI | CONFIRMED (vendor spec) |
| Touch IC | **CST9220**, I²C capacitive | CONFIRMED (Waveshare 2.16 board) |
| Prototype board | Waveshare **ESP32-S3-Touch-AMOLED-2.16** | CONFIRMED orderable |
| Product bare panel | Tailorpixels **TOH216XST-01CG1** class | lead (quote-based) |
| Active area | **38.39 × 38.39 mm** | vendor page — **verify with calipers** (HW-007) |
| Module outline | **`[MEASURE]`** — 40.29×41.09 mm *(Tailorpixels)* vs 44.4×45.4 mm *(a reseller listing)* **conflict** | **unverified** — open the Waveshare `dimensions` 2D drawing + caliper a sample |
| Cover-glass / case width | **`[MEASURE]`** — fits ~44–50 mm; realistic case is **~47–50 mm** (top of wrist range) | **unverified placeholder** |
| FPC connector / pinout | **`[unknown]`** for the 2.16″ bare panel | not published on the pages read |

**Firmware target that is locked now: `kScreenW = kScreenH = 480`.** The physical/mechanical numbers
above stay placeholders until Track-A (KiCad/case) measures them.

## Firmware impact

Retargeting the sim/UI from 410×502 to 480×480 is **SMALL** — see
[`firmware-square-display-retarget.md`](firmware-square-display-retarget.md). Square (vs the round
466×466 alternative) is what keeps it SMALL: no corner-clipping redesign.

## Risks / open items (HW-015)

1. **Dimensions unverified.** The dev-board outline is image-only; two reseller figures disagree
   (40.29×41.09 vs 44.4×45.4 mm). Open Waveshare's `ESP32-S3-Touch-AMOLED-2.16` repo `dimensions/`
   2D drawing and caliper a sample **before** locking the square case geometry and the board outline
   in `hardware/gen/design_totem.py`.
2. **Case width is tight.** The ~47–50 mm realistic case sits at the top of the wrist-watch range;
   a 44–46 mm square case is likely **not** achievable with this panel. Cost of the "biggest square
   area" choice — recorded, not solved.
3. **Touch driver.** CO5300 has Espressif's `esp_lcd_co5300` (v2.2.0, needs ESP-IDF ≥ 5.4, QSPI).
   **CST9220** touch likely needs a driver port from Waveshare's example (not in the IDF registry as a
   first-class component, per the research pass).
4. **LVGL-on-this-board unconfirmed.** `esp_lvgl_port` over the generic `esp_lcd` CO5300 driver should
   work but was not verified on the 2.16″ board specifically.
5. **Bare-panel buy is a lead, not a confirmed SKU.** Tailorpixels lists no stock/MOQ/FPC; confirm the
   FPC connector and whether touch is bundled (on-cell) before committing the flex/aperture.
6. **Pixel count ↑ 5.5%+** vs 410×502 → QSPI flush cost rises proportionally; the 410×502 frame rate is
   already the #1 unmeasured hardware unknown. Measure on the 2.16″ board during bring-up.

## Sources

Vendor pages read during the 2026-11-08 research pass (Waveshare 2.16/2.06/1.75/1.43C product pages,
Tailorpixels 2.16/1.43 panel pages, NoseDisplay 1.75″, LilyGO T-Display-S3-AMOLED-1.43 & T4-S3 wikis,
Makerfabs MTEA178CH, LCD Mall 1.508″). URLs are in the table. Treat all as **vendor claims to verify
with calipers** per HW-007.
