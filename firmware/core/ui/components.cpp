#include "core/ui/components.hpp"

#include <algorithm>

namespace totem::ui {
namespace {

namespace tk = totem::ui::tokens;

// Map a type-role point size to the nearest enabled built-in Montserrat font (14 / 20 / 48 are
// the sizes enabled in lv_conf.h; title/body share 20, label/caption share 14).
const lv_font_t* fontFor(int size) {
    if (size >= tk::kTypeDisplay) return &lv_font_montserrat_48;
    if (size >= tk::kTypeBody) return &lv_font_montserrat_20;
    return &lv_font_montserrat_14;
}

lv_obj_t* box(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t* label(lv_obj_t* parent, const char* text, int size, uint32_t color) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, fontFor(size), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, text);
    return l;
}

}  // namespace

lv_obj_t* tile(lv_obj_t* parent, int x, int y, int w, int h, bool active) {
    lv_obj_t* o = box(parent);
    lv_obj_set_size(o, w, h);
    lv_obj_align(o, LV_ALIGN_TOP_LEFT, x, y);
    lv_obj_set_style_radius(o, tk::kRadiusCard, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(tk::kSurface), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o, tk::kStrokeThin, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(active ? tk::kAccent : tk::kTrack), 0);
    return o;
}

lv_obj_t* chip(lv_obj_t* parent, const char* text, tokens::Severity severity) {
    const uint32_t color = tk::severityColor(severity);
    lv_obj_t* o = box(parent);
    lv_obj_set_size(o, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(o, tk::kRadiusChip, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, tk::kStrokeThin, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_pad_hor(o, tk::kSpaceUnit, 0);
    lv_obj_set_style_pad_ver(o, tk::kSpaceUnit / 2, 0);
    lv_obj_t* l = label(o, text, tk::kTypeLabel, color);
    lv_obj_center(l);
    return o;
}

lv_obj_t* readout(lv_obj_t* parent, const char* labelText, const char* value, int typeRole) {
    lv_obj_t* o = box(parent);
    lv_obj_set_size(o, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(o, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(o, tk::kSpaceUnit / 2, 0);
    label(o, labelText, tk::kTypeLabel, tk::kTextLo);
    label(o, value, typeRole, tk::kTextHi);
    return o;
}

lv_obj_t* bar(lv_obj_t* parent, int x, int y, int w, int h, int fillPx, bool warn) {
    lv_obj_t* track = box(parent);
    lv_obj_set_size(track, w, h);
    lv_obj_align(track, LV_ALIGN_TOP_LEFT, x, y);
    lv_obj_set_style_radius(track, h / 2, 0);
    lv_obj_set_style_bg_color(track, lv_color_hex(tk::kTrack), 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);

    lv_obj_t* fill = box(track);
    lv_obj_set_size(fill, std::clamp(fillPx, 0, w), h);
    lv_obj_align(fill, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_radius(fill, h / 2, 0);
    lv_obj_set_style_bg_color(fill, lv_color_hex(warn ? tk::kWarn : tk::kAccent), 0);
    lv_obj_set_style_bg_opa(fill, LV_OPA_COVER, 0);
    return track;
}

lv_obj_t* header(lv_obj_t* parent, const char* title) {
    lv_obj_t* l = label(parent, title, tk::kTypeTitle, tk::kTextHi);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, tk::kSpaceUnit * 2);
    return l;
}

}  // namespace totem::ui
