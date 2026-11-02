#include "core/ui/mesh_screen_lvgl.hpp"

#include <lvgl.h>

#include <cstdio>
#include <string>

#include "core/ui/tokens.hpp"

namespace totem::ui {
namespace {

namespace tk = totem::ui::tokens;

// Map a token point-size to the nearest enabled built-in Montserrat font (same ramp as
// shell_lvgl.cpp -- 14 / 20 / 48 are the fonts enabled in lv_conf.h).
const lv_font_t* fontFor(int size) {
    if (size >= tk::kSizeDisplay) return &lv_font_montserrat_48;
    if (size >= tk::kSizeBody) return &lv_font_montserrat_20;
    return &lv_font_montserrat_14;
}

lv_obj_t* makeLabel(lv_obj_t* parent, int size, uint32_t color) {
    lv_obj_t* lbl = lv_label_create(parent);
    lv_obj_set_style_text_font(lbl, fontFor(size), 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(color), 0);
    return lbl;
}

}  // namespace

MeshScreenLvgl::MeshScreenLvgl() {
    lv_obj_t* scr = lv_screen_active();

    // Full-screen layer for the whole mesh view (shown/hidden as a unit over the face).
    root_ = lv_obj_create(scr);
    lv_obj_remove_style_all(root_);
    lv_obj_set_size(root_, lv_pct(100), lv_pct(100));
    lv_obj_align(root_, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(root_, lv_color_hex(tk::kBg), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);  // opaque: fully covers the face
    lv_obj_set_style_pad_all(root_, 0, 0);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);  // starts hidden; face is the default view

    // Content layer translated by the crown.
    content_ = lv_obj_create(root_);
    lv_obj_remove_style_all(content_);
    lv_obj_set_size(content_, lv_pct(100), lv_pct(100));
    lv_obj_align(content_, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_clear_flag(content_, LV_OBJ_FLAG_SCROLLABLE);

    title_ = makeLabel(content_, tk::kSizeBody, tk::kAccent);  // brass header
    lv_label_set_text(title_, "MESH");
    lv_obj_align(title_, LV_ALIGN_TOP_MID, 0, tk::kSpaceUnit * 2);

    empty_ = makeLabel(content_, tk::kSizeLabel, tk::kTextLo);
    lv_label_set_text(empty_, "no conversations");
    lv_obj_align(empty_, LV_ALIGN_TOP_MID, 0, tk::kSpaceUnit * 8);
}

void MeshScreenLvgl::setVisible(bool on) {
    visible_ = on;
    if (on)
        lv_obj_clear_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

void MeshScreenLvgl::render(const MeshScreenModel& m, int scrollY) {
    lv_obj_set_style_translate_y(content_, scrollY, 0);

    const auto& rows = m.rows();
    lv_obj_add_flag(empty_, LV_OBJ_FLAG_HIDDEN);
    if (rows.empty()) lv_obj_clear_flag(empty_, LV_OBJ_FLAG_HIDDEN);

    // Grow the label pool to match the row count (labels are reused across frames).
    while (rowLabels_.size() < rows.size()) {
        lv_obj_t* lbl = makeLabel(content_, tk::kSizeLabel, tk::kTextHi);
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_DOT);
        lv_obj_set_width(lbl, lv_pct(92));
        rowLabels_.push_back(lbl);
    }

    const int rowStride = tk::kSpaceUnit * 5;  // vertical rhythm per conversation row
    const int top = tk::kSpaceUnit * 8;        // below the title
    for (size_t i = 0; i < rowLabels_.size(); ++i) {
        lv_obj_t* lbl = rowLabels_[i];
        if (i >= rows.size()) {
            lv_obj_add_flag(lbl, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(lbl, LV_OBJ_FLAG_HIDDEN);
        const ConvRow& r = rows[i];

        // Verified -> brass accent + a dot glyph; unverified -> muted grey + a warn glyph.
        const char* glyph = r.verified ? LV_SYMBOL_OK : LV_SYMBOL_WARNING;
        lv_obj_set_style_text_color(lbl, lv_color_hex(r.verified ? tk::kAccent : tk::kTextLo), 0);

        char buf[160];
        if (r.unread > 0) {
            std::snprintf(buf, sizeof(buf), "%s %s (%d)  %s", glyph, r.name.c_str(), r.unread,
                          r.lastBody.c_str());
        } else {
            std::snprintf(buf, sizeof(buf), "%s %s  %s", glyph, r.name.c_str(), r.lastBody.c_str());
        }
        lv_label_set_text(lbl, buf);
        lv_obj_align(lbl, LV_ALIGN_TOP_LEFT, tk::kSpaceUnit * 2,
                     top + static_cast<int>(i) * rowStride);
    }
}

}  // namespace totem::ui
