#pragma once
// LVGL component factories for the luxe-tactical design system. Each factory applies the
// tokens (core/ui/tokens.hpp) so screens never hand-write the lv_obj_set_style_* sequences
// for these shared widgets. Geometry decisions (grids, bar fill) come from core/ui/layout.hpp;
// callers compute positions/sizes and pass them in. LVGL-dependent: lives in totem_ui only.
#include <lvgl.h>

#include "core/ui/tokens.hpp"

namespace totem::ui {

// A card/tile: kSurface fill, kRadiusCard corners; a brass (kAccent) border when active, else
// a thin kTrack border. Positioned + sized by the caller (use layout::gridCells for grids).
lv_obj_t* tile(lv_obj_t* parent, int x, int y, int w, int h, bool active);

// A pill chip with text, coloured by severity (tokens::severityColor), kRadiusChip.
lv_obj_t* chip(lv_obj_t* parent, const char* text, tokens::Severity severity);

// A label (kTextLo, kTypeLabel) stacked over a value (kTextHi, the given typeRole point size,
// e.g. tokens::kTypeBody). Returns the container; children are the label then the value.
lv_obj_t* readout(lv_obj_t* parent, const char* label, const char* value, int typeRole);

// A horizontal bar: kTrack track w*h at (x,y), filled fillPx wide in kAccent (kWarn if warn).
// Returns the track; the fill is its only child. fillPx is clamped to [0, w].
lv_obj_t* bar(lv_obj_t* parent, int x, int y, int w, int h, int fillPx, bool warn);

// A screen title band (kTypeTitle, kTextHi) across the top.
lv_obj_t* header(lv_obj_t* parent, const char* title);

}  // namespace totem::ui
