#pragma once
// Luxe-tactical design tokens for the TOTEM watch face.
//
// Theme intent: a deep-black field with a single restrained metallic accent, read like a
// machined instrument -- "luxe" (precious, understated) meets "tactical" (legible,
// unlit, no decoration). One coherent set; constexpr values only, no behaviour, NO LVGL.
//
// Accent choice: WARM BRASS (0xC8A15A). A desaturated champagne-brass was chosen over a
// cool steel: against pure black it reads as a precious metal (the "luxe" note) while
// staying muted enough to feel like an engraved instrument marking rather than gold
// jewellery. It is the single accent -- used for the active profile marker only, so the
// eye maps "brass == current mode" at a glance.
//
// Colours are 0xRRGGBB (24-bit). Convert at the LVGL boundary (e.g. lv_color_hex(kBg)).
#include <cstdint>

namespace totem::ui::tokens {

// --- Palette -------------------------------------------------------------------------
inline constexpr uint32_t kBg = 0x000000;      // deep black field
inline constexpr uint32_t kAccent = 0xC8A15A;  // warm brass -- the one metallic accent
inline constexpr uint32_t kTextHi = 0xF2F2EF;  // near-white: primary readout (time)
inline constexpr uint32_t kTextLo = 0x8A8A86;  // muted grey: secondary readouts
inline constexpr uint32_t kWarn = 0xD0503C;    // muted alert red -- reserved for warnings/alerts only

// --- Type ramp (point sizes; map to the nearest built-in font at the LVGL boundary) --
inline constexpr int kSizeDisplay = 48;  // the time -- hero element
inline constexpr int kSizeBody = 20;     // battery / hours-left readouts
inline constexpr int kSizeLabel = 14;    // the small profile label / captions

// --- Spacing -------------------------------------------------------------------------
inline constexpr int kSpaceUnit = 8;  // base rhythm; multiply for larger gaps

}  // namespace totem::ui::tokens
