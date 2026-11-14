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
inline constexpr uint32_t kSurface = 0x141412;  // raised surface / card fill
inline constexpr uint32_t kTrack = 0x2A2A28;    // gauge/arc track + dividers
inline constexpr uint32_t kTextMut = 0x55554F;  // muted / disabled text

// --- Screen geometry (the 480x480 square AMOLED panel) --------------------------------
inline constexpr int kScreenW = 480;
inline constexpr int kScreenH = 480;
// The case bezel rounds the square. Content stays inside this inset, which clears the
// corner arc (inset > radius * (1 - 1/sqrt(2))). The frame drawn on each screen uses the radius.
inline constexpr int kCornerRadius = 88;
inline constexpr int kSafeInset = 40;

// --- Type ramp (point sizes; map to the nearest built-in font at the LVGL boundary) --
inline constexpr int kTypeDisplay = 48;  // the time -- hero element
inline constexpr int kTypeTitle = 28;    // screen titles
inline constexpr int kTypeBody = 20;     // battery / hours-left readouts
inline constexpr int kTypeLabel = 14;    // the small profile label / captions
inline constexpr int kTypeCaption = 12;  // finest print: units, footnotes

// Legacy names, kept as aliases of the role names above (do not remove).
inline constexpr int kSizeDisplay = kTypeDisplay;
inline constexpr int kSizeBody = kTypeBody;
inline constexpr int kSizeLabel = kTypeLabel;

// --- Shape ---------------------------------------------------------------------------
inline constexpr int kRadiusCard = 12;
inline constexpr int kRadiusChip = 8;
inline constexpr int kStrokeThin = 2;
inline constexpr int kStrokeThick = 4;

// --- Spacing -------------------------------------------------------------------------
inline constexpr int kSpaceUnit = 8;  // base rhythm; multiply for larger gaps

// --- Semantic resolvers --------------------------------------------------------------
enum class Severity : uint8_t { Neutral, Info, Caution, Alert };

// Severity -> colour:
//   Alert   -> kWarn     (the only use of red: something needs attention now)
//   Caution -> kAccent   (brass)
//   Info    -> kAccent   (brass)
//   Neutral -> kTextLo   (muted grey; also the fallback for unknown values)
constexpr uint32_t severityColor(Severity s) {
    switch (s) {
        case Severity::Alert: return kWarn;
        case Severity::Caution: return kAccent;
        case Severity::Info: return kAccent;
        default: return kTextLo;
    }
}

// armory::Category (as its underlying int, to keep this header dependency-free) -> colour.
// Values matched (see core/armory/signature.hpp): Tracker=0, Camera=1, Bodycam=2, Drone=3,
// Glasses=4, Unknown=5.
//   Tracker(0), Camera(1), Bodycam(2) -> kWarn   (a surveillance/stalking threat to the wearer:
//                                        TrackerWatch only emits Tracker for a SEPARATED tracker
//                                        that may be following the user, so it warrants the alert
//                                        glyph just as much as a surveillance camera does)
//   Drone(3)                          -> kAccent (airborne, notable but not hostile by default)
//   everything else                   -> kTextLo (Glasses, Unknown, out-of-range)
constexpr uint32_t categoryColor(int category) {
    switch (category) {
        case 0:
        case 1:
        case 2: return kWarn;
        case 3: return kAccent;
        default: return kTextLo;
    }
}

}  // namespace totem::ui::tokens
