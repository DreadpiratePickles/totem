#include "core/ui/wellness_screen_lvgl.hpp"

#include <lvgl.h>

#include <algorithm>
#include <cstdio>

#include "core/ui/layout.hpp"
#include "core/ui/tokens.hpp"

namespace totem::ui {
namespace {

namespace tk = totem::ui::tokens;

// Same font ramp as mesh/armory (14 / 20 / 48 are enabled in lv_conf.h).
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

// Warn accent for the illness chip / fall banner: a warm red, deliberately outside the brass
// token set so "something is wrong" never reads as a mode marker. Local to this screen.
// Alert colour now lives in the shared design tokens (tk::kWarn).

constexpr int kRingSize = 168;
constexpr int kRingTop = tk::kSpaceUnit * 6;
constexpr int kTileCols = 2;

const char* kTileCaps[4] = {"HR", "SpO2", "RESP", "HRV"};

}  // namespace

WellnessScreenLvgl::WellnessScreenLvgl() {
    lv_obj_t* scr = lv_screen_active();

    root_ = lv_obj_create(scr);
    lv_obj_remove_style_all(root_);
    lv_obj_set_size(root_, lv_pct(100), lv_pct(100));
    lv_obj_align(root_, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(root_, lv_color_hex(tk::kBg), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);  // opaque: fully covers the screens below
    lv_obj_set_style_pad_all(root_, 0, 0);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);  // starts hidden; face is the default view

    content_ = makeBox(root_);
    lv_obj_set_size(content_, lv_pct(100), lv_pct(100));
    lv_obj_align(content_, LV_ALIGN_TOP_LEFT, 0, 0);

    title_ = makeLabel(content_, tk::kTypeBody, tk::kAccent);
    lv_label_set_text(title_, "WELLNESS");
    lv_obj_align(title_, LV_ALIGN_TOP_MID, 0, tk::kSpaceUnit * 2);

    // Readiness ring (hero): a 270-degree brass arc over a muted track, no knob.
    ring_ = lv_arc_create(content_);
    lv_obj_set_size(ring_, kRingSize, kRingSize);
    lv_obj_align(ring_, LV_ALIGN_TOP_MID, 0, kRingTop);
    lv_arc_set_rotation(ring_, 135);
    lv_arc_set_bg_angles(ring_, 0, 270);
    lv_arc_set_range(ring_, 0, 100);
    lv_arc_set_value(ring_, 0);
    lv_obj_remove_style(ring_, nullptr, LV_PART_KNOB);
    lv_obj_clear_flag(ring_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(ring_, 12, LV_PART_MAIN);
    lv_obj_set_style_arc_width(ring_, 12, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(ring_, lv_color_hex(tk::kTrack), LV_PART_MAIN);
    lv_obj_set_style_arc_color(ring_, lv_color_hex(tk::kAccent), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(ring_, true, LV_PART_INDICATOR);

    ringVal_ = makeLabel(content_, tk::kTypeDisplay, tk::kTextHi);
    lv_label_set_text(ringVal_, "--");
    lv_obj_align(ringVal_, LV_ALIGN_TOP_MID, 0, kRingTop + kRingSize / 2 - 30);

    ringCap_ = makeLabel(content_, tk::kTypeLabel, tk::kTextLo);
    lv_label_set_text(ringCap_, "READINESS");
    lv_obj_align(ringCap_, LV_ALIGN_TOP_MID, 0, kRingTop + kRingSize - 34);

    // Vitals tiles: 2x2 grid below the ring.
    const int margin = tk::kSpaceUnit * 2;
    const int gap = tk::kSpaceUnit;
    const auto cells = gridCells(tk::kScreenW, margin, gap, kTileCols);
    const int tileW = cells[0].w;
    const int tileH = tk::kSpaceUnit * 7;
    const int tilesTop = kRingTop + kRingSize + tk::kSpaceUnit * 2;
    for (int i = 0; i < 4; ++i) {
        const int col = i % kTileCols;
        const int row = i / kTileCols;
        lv_obj_t* box = makeBox(content_);
        lv_obj_set_size(box, tileW, tileH);
        lv_obj_align(box, LV_ALIGN_TOP_LEFT, cells[col].x, tilesTop + row * (tileH + gap));
        lv_obj_set_style_radius(box, 6, 0);
        lv_obj_set_style_border_width(box, 1, 0);
        lv_obj_set_style_border_color(box, lv_color_hex(tk::kTextLo), 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
        tileBox_[i] = box;

        tileCap_[i] = makeLabel(box, tk::kTypeLabel, tk::kTextLo);
        lv_label_set_text(tileCap_[i], kTileCaps[i]);
        lv_obj_align(tileCap_[i], LV_ALIGN_TOP_LEFT, tk::kSpaceUnit, tk::kSpaceUnit - 2);

        tileVal_[i] = makeLabel(box, tk::kTypeBody, tk::kTextHi);
        lv_label_set_text(tileVal_[i], "--");
        lv_obj_align(tileVal_[i], LV_ALIGN_BOTTOM_LEFT, tk::kSpaceUnit, -(tk::kSpaceUnit - 2));
    }

    // Illness chip + strain readout below the tiles.
    const int chipTop = tilesTop + 2 * tileH + gap + tk::kSpaceUnit * 2;
    chip_ = makeBox(content_);
    lv_obj_set_size(chip_, 150, tk::kSpaceUnit * 4);
    lv_obj_align(chip_, LV_ALIGN_TOP_LEFT, margin, chipTop);
    lv_obj_set_style_radius(chip_, tk::kSpaceUnit * 2, 0);
    lv_obj_set_style_border_width(chip_, 1, 0);
    lv_obj_set_style_bg_opa(chip_, LV_OPA_TRANSP, 0);
    chipLbl_ = makeLabel(chip_, tk::kTypeLabel, tk::kTextLo);
    lv_obj_center(chipLbl_);

    strain_ = makeLabel(content_, tk::kTypeLabel, tk::kTextHi);
    lv_obj_align(strain_, LV_ALIGN_TOP_LEFT, margin, chipTop + tk::kSpaceUnit * 5);

    // Fall banner: pinned to the top of the (unscrolled) root so it is never scrolled away.
    banner_ = makeBox(root_);
    lv_obj_set_size(banner_, lv_pct(100), tk::kSpaceUnit * 5);
    lv_obj_align(banner_, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(banner_, lv_color_hex(tk::kWarn), 0);
    lv_obj_set_style_bg_opa(banner_, LV_OPA_COVER, 0);
    bannerLbl_ = makeLabel(banner_, tk::kTypeBody, tk::kTextHi);
    lv_label_set_text(bannerLbl_, LV_SYMBOL_WARNING "  FALL DETECTED");
    lv_obj_center(bannerLbl_);
    lv_obj_add_flag(banner_, LV_OBJ_FLAG_HIDDEN);
}

void WellnessScreenLvgl::setVisible(bool on) {
    visible_ = on;
    if (on)
        lv_obj_clear_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

void WellnessScreenLvgl::render(const WellnessScreenModel& m, int scrollY) {
    const WellnessView& v = m.view();
    lv_obj_set_style_translate_y(content_, scrollY, 0);

    // Readiness ring: empty + "--" while warming up.
    char buf[48];
    if (v.readiness < 0) {
        lv_arc_set_value(ring_, 0);
        lv_label_set_text(ringVal_, "--");
    } else {
        lv_arc_set_value(ring_, std::clamp(v.readiness, 0, 100));
        std::snprintf(buf, sizeof(buf), "%d", v.readiness);
        lv_label_set_text(ringVal_, buf);
    }
    lv_obj_align(ringVal_, LV_ALIGN_TOP_MID, 0, kRingTop + kRingSize / 2 - 30);

    // Vitals tiles. A 0 means "no current value" (the service's convention) -> "--".
    const int vals[4] = {v.hr, v.spo2, v.resp, v.rmssd};
    const char* fmts[4] = {"%d bpm", "%d %%", "%d /min", "%d ms"};
    for (int i = 0; i < 4; ++i) {
        if (vals[i] <= 0)
            std::snprintf(buf, sizeof(buf), "--");
        else
            std::snprintf(buf, sizeof(buf), fmts[i], vals[i]);
        lv_label_set_text(tileVal_[i], buf);
    }

    // Illness chip: muted at Normal, brass at Watch, warn accent at Elevated.
    const char* chipText = v.illnessState >= 2 ? "ELEVATED" : v.illnessState == 1 ? "WATCH" : "ILLNESS: OK";
    const tk::Severity chipSeverity = v.illnessState >= 2   ? tk::Severity::Alert
                                      : v.illnessState == 1 ? tk::Severity::Caution
                                                            : tk::Severity::Neutral;
    const uint32_t chipColor = tk::severityColor(chipSeverity);
    lv_obj_set_style_border_color(chip_, lv_color_hex(chipColor), 0);
    lv_obj_set_style_text_color(chipLbl_, lv_color_hex(chipColor), 0);
    if (v.illnessState >= 1) {
        std::snprintf(buf, sizeof(buf), "%s %d", chipText, v.illnessScore);
        lv_label_set_text(chipLbl_, buf);
    } else {
        lv_label_set_text(chipLbl_, chipText);
    }
    lv_obj_center(chipLbl_);

    // Strain: coreTempC is centi-degC, psi is x10. Both are ESTIMATES -> "est.".
    if (v.coreTempC <= 0) {
        lv_label_set_text(strain_, "core -- est.   PSI --");
    } else {
        std::snprintf(buf, sizeof(buf), "core %d.%d C est.   PSI %d.%d", v.coreTempC / 100,
                      (v.coreTempC % 100) / 10, v.psi / 10, v.psi % 10);
        lv_label_set_text(strain_, buf);
    }

    if (v.fallActive)
        lv_obj_clear_flag(banner_, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(banner_, LV_OBJ_FLAG_HIDDEN);
}

}  // namespace totem::ui
