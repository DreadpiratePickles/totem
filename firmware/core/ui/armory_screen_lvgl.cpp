#include "core/ui/armory_screen_lvgl.hpp"

#include <lvgl.h>

#include <algorithm>
#include <cstdio>

#include "core/ui/layout.hpp"
#include "core/ui/tokens.hpp"

namespace totem::ui {
namespace {

namespace tk = totem::ui::tokens;

// Same font ramp as mesh_screen_lvgl.cpp (14 / 20 / 48 are enabled in lv_conf.h).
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

// Map rssi (dBm) to a 0..100 strength: -100 dBm -> 0, -30 dBm -> 100.
int rssiPct(int rssi) { return std::clamp((rssi + 100) * 100 / 70, 0, 100); }

constexpr int kTileCols = 3;
constexpr int kTileCount = 7;  // submode tiles; must match ArmoryScreenModel::tiles().size()
constexpr int kBarMaxW = 120;

// The square's rounded safe area. Tiles fill the upper half; the feed fills the lower half
// down to a pinned footer. kFeedTop stays below the last tile row.
constexpr int kTilesTop = tk::kSafeInset + 52;
constexpr int kTileH = 72;
constexpr int kTileRows = (kTileCount + kTileCols - 1) / kTileCols;
constexpr int kFeedTop = kTilesTop + kTileRows * (kTileH + tk::kSpaceUnit) + tk::kSpaceUnit;
constexpr int kRowStride = tk::kSpaceUnit * 6;

}  // namespace

ArmoryScreenLvgl::ArmoryScreenLvgl() {
    lv_obj_t* scr = lv_screen_active();

    root_ = lv_obj_create(scr);
    lv_obj_remove_style_all(root_);
    lv_obj_set_size(root_, lv_pct(100), lv_pct(100));
    lv_obj_align(root_, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(root_, lv_color_hex(tk::kBg), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);  // opaque: fully covers the face / mesh
    lv_obj_set_style_pad_all(root_, 0, 0);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);  // starts hidden; face is the default view

    // Rounded bezel, same aperture as the mesh screen.
    {
        lv_obj_t* frame = makeBox(root_);
        const int inset = 10;
        lv_obj_set_size(frame, tk::kScreenW - inset * 2, tk::kScreenH - inset * 2);
        lv_obj_align(frame, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_style_radius(frame, tk::kCornerRadius, 0);
        lv_obj_set_style_border_width(frame, tk::kStrokeThin, 0);
        lv_obj_set_style_border_color(frame, lv_color_hex(tk::kAccent), 0);
        lv_obj_set_style_border_opa(frame, LV_OPA_40, 0);
        lv_obj_set_style_bg_opa(frame, LV_OPA_TRANSP, 0);
    }

    content_ = makeBox(root_);
    lv_obj_set_size(content_, lv_pct(100), lv_pct(100));
    lv_obj_align(content_, LV_ALIGN_TOP_LEFT, 0, 0);

    title_ = makeLabel(content_, tk::kTypeBody, tk::kAccent);
    lv_label_set_text(title_, "ARMORY");
    lv_obj_align(title_, LV_ALIGN_TOP_MID, 0, tk::kSafeInset);

    // Toggle strip: 3 rows x 3 columns. Tiles are tall enough to fill the upper half of the square.
    const int margin = tk::kSafeInset;
    const int gap = tk::kSpaceUnit;
    const auto cells = gridCells(tk::kScreenW, margin, gap, kTileCols);
    const int tileW = cells[0].w;
    const int tileH = kTileH;
    const int tilesTop = kTilesTop;
    for (int i = 0; i < kTileCount; ++i) {
        const int col = i % kTileCols;
        const int row = i / kTileCols;
        lv_obj_t* box = makeBox(content_);
        lv_obj_set_size(box, tileW, tileH);
        lv_obj_align(box, LV_ALIGN_TOP_LEFT, cells[col].x, tilesTop + row * (tileH + gap));
        lv_obj_set_style_radius(box, 6, 0);
        lv_obj_set_style_border_width(box, 1, 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        tileBox_[i] = box;

        lv_obj_t* lbl = makeLabel(box, tk::kTypeLabel, tk::kTextLo);
        lv_obj_center(lbl);
        tileLbl_[i] = lbl;
    }

    empty_ = makeLabel(content_, tk::kTypeBody, tk::kTextLo);
    lv_label_set_text(empty_, "no detections");
    lv_obj_align(empty_, LV_ALIGN_TOP_MID, 0, kFeedTop + tk::kSpaceUnit * 2);

    footer_ = makeLabel(root_, tk::kTypeLabel, tk::kTextMut);
    lv_label_set_text(footer_, "LISTEN ONLY");
    lv_obj_align(footer_, LV_ALIGN_BOTTOM_MID, 0, -tk::kSafeInset);
}

void ArmoryScreenLvgl::setVisible(bool on) {
    visible_ = on;
    if (on)
        lv_obj_clear_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

void ArmoryScreenLvgl::render(const ArmoryScreenModel& m, int scrollY) {
    lv_obj_set_style_translate_y(content_, scrollY, 0);

    // Toggle strip: enabled -> solid brass cell + black text; disabled -> outlined muted cell.
    const auto& tiles = m.tiles();
    for (size_t i = 0; i < tiles.size(); ++i) {
        const bool on = tiles[i].enabled;
        lv_obj_set_style_bg_color(tileBox_[i], lv_color_hex(on ? tk::kAccent : tk::kBg), 0);
        lv_obj_set_style_border_color(tileBox_[i], lv_color_hex(on ? tk::kAccent : tk::kTextLo), 0);
        lv_obj_set_style_text_color(tileLbl_[i], lv_color_hex(on ? tk::kBg : tk::kTextLo), 0);
        lv_label_set_text(tileLbl_[i], tiles[i].label);
        lv_obj_center(tileLbl_[i]);
    }

    // Detection feed.
    const auto& rows = m.rows();
    lv_obj_add_flag(empty_, LV_OBJ_FLAG_HIDDEN);
    if (rows.empty()) lv_obj_clear_flag(empty_, LV_OBJ_FLAG_HIDDEN);

    while (feed_.size() < rows.size()) {
        FeedRow fr;
        fr.glyph = makeLabel(content_, tk::kTypeLabel, tk::kTextLo);  // muted warn glyph
        lv_label_set_text(fr.glyph, LV_SYMBOL_WARNING);
        fr.label = makeLabel(content_, tk::kTypeLabel, tk::kTextHi);
        lv_label_set_long_mode(fr.label, LV_LABEL_LONG_DOT);
        lv_obj_set_width(fr.label, tk::kScreenW - tk::kSafeInset * 2 - kBarMaxW - tk::kSpaceUnit * 6);
        fr.bar = makeBox(content_);
        lv_obj_set_height(fr.bar, 6);
        lv_obj_set_style_radius(fr.bar, 3, 0);
        lv_obj_set_style_bg_opa(fr.bar, LV_OPA_COVER, 0);
        feed_.push_back(fr);
    }

    const int rowStride = kRowStride;
    const int top = kFeedTop;
    const int margin = tk::kSafeInset;
    for (size_t i = 0; i < feed_.size(); ++i) {
        FeedRow& fr = feed_[i];
        if (i >= rows.size()) {
            lv_obj_add_flag(fr.glyph, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(fr.label, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(fr.bar, LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_clear_flag(fr.label, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(fr.bar, LV_OBJ_FLAG_HIDDEN);
        const DetectRow& r = rows[i];

        // Camera / Bodycam (surveillance) hits get a muted warn glyph; others leave it hidden.
        const bool warn = tk::categoryColor(static_cast<int>(r.cat)) == tk::kWarn;
        char buf[96];
        std::snprintf(buf, sizeof(buf), "%s  x%u", r.label.c_str(), static_cast<unsigned>(r.hits));
        lv_label_set_text(fr.label, buf);
        lv_obj_set_style_text_color(fr.label, lv_color_hex(tk::categoryColor(static_cast<int>(r.cat))), 0);
        const int y = top + static_cast<int>(i) * rowStride;
        if (warn)
            lv_obj_clear_flag(fr.glyph, LV_OBJ_FLAG_HIDDEN);
        else
            lv_obj_add_flag(fr.glyph, LV_OBJ_FLAG_HIDDEN);
        lv_obj_align(fr.glyph, LV_ALIGN_TOP_LEFT, margin, y);
        lv_obj_align(fr.label, LV_ALIGN_TOP_LEFT, margin + tk::kSpaceUnit * 3, y);

        // rssi bar: width ~ signal strength, brass when strong, muted otherwise.
        const int pct = rssiPct(r.rssi);
        lv_obj_set_width(fr.bar, std::max(2, barFillPx(static_cast<uint64_t>(pct), 100, kBarMaxW)));
        lv_obj_set_style_bg_color(fr.bar, lv_color_hex(pct >= 60 ? tk::kAccent : tk::kTextLo), 0);
        lv_obj_align(fr.bar, LV_ALIGN_TOP_RIGHT, -margin, y + 5);
    }
}

}  // namespace totem::ui
