#include "core/ui/mesh_screen_lvgl.hpp"

#include <lvgl.h>

#include <algorithm>
#include <cstdio>
#include <string>

#include "core/ui/tokens.hpp"

namespace totem::ui {
namespace {

namespace tk = totem::ui::tokens;

const lv_font_t* fontFor(int size) {
    if (size >= tk::kTypeDisplay) return &lv_font_montserrat_48;
    if (size >= tk::kTypeBody) return &lv_font_montserrat_20;
    return &lv_font_montserrat_14;
}

lv_obj_t* makeLabel(lv_obj_t* parent, int size, uint32_t color) {
    lv_obj_t* lbl = lv_label_create(parent);
    lv_obj_set_style_text_font(lbl, fontFor(size), 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(color), 0);
    return lbl;
}

lv_obj_t* makeBox(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

// Rounded bezel. The border is the safe-area aperture; children stay inside kSafeInset.
void addBezel(lv_obj_t* parent) {
    lv_obj_t* frame = makeBox(parent);
    const int inset = 10;
    lv_obj_set_size(frame, tk::kScreenW - inset * 2, tk::kScreenH - inset * 2);
    lv_obj_align(frame, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_radius(frame, tk::kCornerRadius, 0);
    lv_obj_set_style_border_width(frame, tk::kStrokeThin, 0);
    lv_obj_set_style_border_color(frame, lv_color_hex(tk::kAccent), 0);
    lv_obj_set_style_border_opa(frame, LV_OPA_40, 0);
    lv_obj_set_style_bg_opa(frame, LV_OPA_TRANSP, 0);
}

constexpr int kCardH = 96;
constexpr int kHeaderBand = 64;
constexpr int kFooterBand = 36;

}  // namespace

MeshScreenLvgl::MeshScreenLvgl() {
    lv_obj_t* scr = lv_screen_active();

    root_ = lv_obj_create(scr);
    lv_obj_remove_style_all(root_);
    lv_obj_set_size(root_, lv_pct(100), lv_pct(100));
    lv_obj_align(root_, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(root_, lv_color_hex(tk::kBg), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(root_, 0, 0);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);

    addBezel(root_);

    content_ = makeBox(root_);
    lv_obj_set_size(content_, lv_pct(100), lv_pct(100));
    lv_obj_align(content_, LV_ALIGN_TOP_LEFT, 0, 0);

    title_ = makeLabel(content_, tk::kTypeBody, tk::kAccent);
    lv_label_set_text(title_, "MESH");
    lv_obj_align(title_, LV_ALIGN_TOP_MID, 0, tk::kSafeInset);

    lv_obj_t* rule = makeBox(content_);
    lv_obj_set_size(rule, tk::kScreenW - tk::kSafeInset * 2, tk::kStrokeThin);
    lv_obj_align(rule, LV_ALIGN_TOP_MID, 0, tk::kSafeInset + 28);
    lv_obj_set_style_bg_color(rule, lv_color_hex(tk::kAccent), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_40, 0);

    empty_ = makeLabel(content_, tk::kTypeBody, tk::kTextLo);
    lv_label_set_text(empty_, "no conversations");
    lv_obj_align(empty_, LV_ALIGN_CENTER, 0, 12);

    // Pinned to the root so the crown scrolls the cards and not the status line.
    footer_ = makeLabel(root_, tk::kTypeLabel, tk::kTextMut);
    lv_label_set_text(footer_, "OFF GRID");
    lv_obj_align(footer_, LV_ALIGN_BOTTOM_MID, 0, -tk::kSafeInset);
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

    while (rowCards_.size() < rows.size()) {
        lv_obj_t* card = makeBox(content_);
        lv_obj_set_style_radius(card, tk::kRadiusCard, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(tk::kSurface), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(card, tk::kStrokeThin, 0);
        lv_obj_t* lbl = makeLabel(card, tk::kTypeLabel, tk::kTextHi);
        lv_label_set_long_mode(lbl, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(lbl, tk::kScreenW - tk::kSafeInset * 2 - tk::kSpaceUnit * 4);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, tk::kSpaceUnit * 2, 0);
        rowCards_.push_back(card);
        rowLabels_.push_back(lbl);
    }

    const int bandTop = tk::kSafeInset + kHeaderBand;
    const int bandBot = tk::kScreenH - tk::kSafeInset - kFooterBand;
    const int bandH = bandBot - bandTop;
    const int n = static_cast<int>(rows.size());
    int stride = kCardH + tk::kSpaceUnit * 2;
    if (n > 1) {
        const int packed = (bandH - kCardH) / (n - 1);
        stride = std::max(kCardH + tk::kSpaceUnit, std::min(stride, packed));
    }
    const int stackH = n > 0 ? (n - 1) * stride + kCardH : 0;
    int y0 = bandTop;
    if (n > 0 && stackH < bandH) y0 = bandTop + (bandH - stackH) / 2;

    const int cardW = tk::kScreenW - tk::kSafeInset * 2;
    int verified = 0;
    for (size_t i = 0; i < rowCards_.size(); ++i) {
        lv_obj_t* card = rowCards_[i];
        lv_obj_t* lbl = rowLabels_[i];
        if (i >= rows.size()) {
            lv_obj_add_flag(card, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(card, LV_OBJ_FLAG_HIDDEN);
        const ConvRow& r = rows[i];
        if (r.verified) ++verified;
        lv_obj_set_size(card, cardW, kCardH);
        lv_obj_align(card, LV_ALIGN_TOP_MID, 0, y0 + static_cast<int>(i) * stride);
        lv_obj_set_style_border_color(card, lv_color_hex(r.verified ? tk::kAccent : tk::kTrack), 0);

        const char* glyph = r.verified ? LV_SYMBOL_OK : LV_SYMBOL_WARNING;
        lv_obj_set_style_text_color(lbl, lv_color_hex(r.verified ? tk::kAccent : tk::kTextLo), 0);
        char buf[160];
        if (r.unread > 0) {
            std::snprintf(buf, sizeof(buf), "%s  %s\n%d unread\n%s", glyph, r.name.c_str(), r.unread,
                          r.lastBody.c_str());
        } else {
            std::snprintf(buf, sizeof(buf), "%s  %s\n%s", glyph, r.name.c_str(), r.lastBody.c_str());
        }
        lv_label_set_text(lbl, buf);
    }

    char foot[48];
    std::snprintf(foot, sizeof(foot), "OFF GRID   %d VERIFIED", verified);
    lv_label_set_text(footer_, foot);
}

}  // namespace totem::ui
