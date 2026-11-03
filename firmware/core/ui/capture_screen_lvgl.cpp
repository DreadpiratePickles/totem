#include "core/ui/capture_screen_lvgl.hpp"

#include <lvgl.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>

#include "core/ui/tokens.hpp"

namespace totem::ui {
namespace {

namespace tk = totem::ui::tokens;

// Same font ramp as the other screens (14 / 20 / 48 are enabled in lv_conf.h).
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

lv_obj_t* makeBox(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

constexpr long long kBudgetBytes = 2LL * 1024 * 1024;  // CaptureBuffer's default byte budget
constexpr int kBarW = 340;
constexpr int kBarH = 14;
constexpr int kStateTop = tk::kSpaceUnit * 6;
constexpr int kFramesTop = kStateTop + 80;
constexpr int kBarTop = kFramesTop + 130;

}  // namespace

CaptureScreenLvgl::CaptureScreenLvgl() {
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

    title_ = makeLabel(content_, tk::kSizeBody, tk::kAccent);
    lv_label_set_text(title_, "CAPTURE");
    lv_obj_align(title_, LV_ALIGN_TOP_MID, 0, tk::kSpaceUnit * 2);

    stateLbl_ = makeLabel(content_, tk::kSizeBody, tk::kTextLo);
    lv_label_set_text(stateLbl_, "IDLE");
    lv_obj_align(stateLbl_, LV_ALIGN_TOP_MID, 0, kStateTop + tk::kSpaceUnit * 2);

    bandLbl_ = makeLabel(content_, tk::kSizeLabel, tk::kTextLo);
    lv_label_set_text(bandLbl_, "--");
    lv_obj_align(bandLbl_, LV_ALIGN_TOP_MID, 0, kStateTop + tk::kSpaceUnit * 5);

    framesLbl_ = makeLabel(content_, tk::kSizeDisplay, tk::kTextHi);
    lv_label_set_text(framesLbl_, "0");
    lv_obj_align(framesLbl_, LV_ALIGN_TOP_MID, 0, kFramesTop + tk::kSpaceUnit * 2);
    framesCap_ = makeLabel(content_, tk::kSizeLabel, tk::kTextLo);
    lv_label_set_text(framesCap_, "FRAMES");
    lv_obj_align(framesCap_, LV_ALIGN_TOP_MID, 0, kFramesTop + tk::kSpaceUnit * 9);

    // Buffer-fill bar: an outlined track with a left-anchored fill whose width is scaled in render().
    barTrack_ = makeBox(content_);
    lv_obj_set_size(barTrack_, kBarW, kBarH);
    lv_obj_align(barTrack_, LV_ALIGN_TOP_MID, 0, kBarTop);
    lv_obj_set_style_radius(barTrack_, kBarH / 2, 0);
    lv_obj_set_style_border_width(barTrack_, 1, 0);
    lv_obj_set_style_border_color(barTrack_, lv_color_hex(tk::kTextLo), 0);
    lv_obj_set_style_bg_opa(barTrack_, LV_OPA_TRANSP, 0);

    barFill_ = makeBox(barTrack_);
    lv_obj_set_size(barFill_, 0, kBarH - 2);
    lv_obj_align(barFill_, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_set_style_radius(barFill_, (kBarH - 2) / 2, 0);
    lv_obj_set_style_bg_color(barFill_, lv_color_hex(tk::kAccent), 0);
    lv_obj_set_style_bg_opa(barFill_, LV_OPA_COVER, 0);

    bufLbl_ = makeLabel(content_, tk::kSizeLabel, tk::kTextLo);
    lv_label_set_text(bufLbl_, "");
    lv_obj_align(bufLbl_, LV_ALIGN_TOP_MID, 0, kBarTop + kBarH + tk::kSpaceUnit);

    hintLbl_ = makeLabel(content_, tk::kSizeBody, tk::kTextHi);
    lv_label_set_text(hintLbl_, "EXPORT: hold crown");
    lv_obj_align(hintLbl_, LV_ALIGN_TOP_MID, 0, kBarTop + kBarH + tk::kSpaceUnit * 5);

    exportLbl_ = makeLabel(content_, tk::kSizeLabel, tk::kAccent);
    lv_label_set_text(exportLbl_, "");
    lv_obj_align(exportLbl_, LV_ALIGN_TOP_MID, 0, kBarTop + kBarH + tk::kSpaceUnit * 8);
}

void CaptureScreenLvgl::setVisible(bool on) {
    visible_ = on;
    if (on)
        lv_obj_clear_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

void CaptureScreenLvgl::render(const CaptureScreenModel& m, int scrollY) {
    const CaptureView& v = m.view();
    lv_obj_set_style_translate_y(content_, scrollY, 0);

    char buf[96];

    // State: brass CAPTURING vs muted IDLE.
    lv_obj_set_style_text_color(stateLbl_, lv_color_hex(v.capturing ? tk::kAccent : tk::kTextLo), 0);
    lv_label_set_text(stateLbl_, v.capturing ? "CAPTURING" : "IDLE");
    lv_obj_align(stateLbl_, LV_ALIGN_TOP_MID, 0, kStateTop + tk::kSpaceUnit * 2);

    // Band + channel (band: armory::Band, Ble=1 / Wifi24=2; 0 before the first state event).
    if (v.band == 2)
        std::snprintf(buf, sizeof(buf), "WI-FI 2.4  CH %d", v.channel);
    else if (v.band == 1)
        std::snprintf(buf, sizeof(buf), "BLE  CH %d", v.channel);
    else
        std::snprintf(buf, sizeof(buf), "--");
    lv_label_set_text(bandLbl_, buf);
    lv_obj_align(bandLbl_, LV_ALIGN_TOP_MID, 0, kStateTop + tk::kSpaceUnit * 5);

    std::snprintf(buf, sizeof(buf), "%d", v.frames);
    lv_label_set_text(framesLbl_, buf);
    lv_obj_align(framesLbl_, LV_ALIGN_TOP_MID, 0, kFramesTop + tk::kSpaceUnit * 2);

    // Buffer fill vs the 2 MB budget; warn-red when nearly full (oldest records start evicting).
    const long long bytes = std::min<long long>(v.bytes, kBudgetBytes);
    const int fillW = static_cast<int>(bytes * (kBarW - 2) / kBudgetBytes);
    lv_obj_set_width(barFill_, std::max(v.bytes > 0 ? 2 : 0, fillW));
    const bool nearFull = v.bytes * 10LL >= kBudgetBytes * 9;
    lv_obj_set_style_bg_color(barFill_, lv_color_hex(nearFull ? tk::kWarn : tk::kAccent), 0);
    std::snprintf(buf, sizeof(buf), "%lld KB / %lld KB", bytes / 1024, kBudgetBytes / 1024);
    lv_label_set_text(bufLbl_, buf);
    lv_obj_align(bufLbl_, LV_ALIGN_TOP_MID, 0, kBarTop + kBarH + tk::kSpaceUnit);

    // Last export (the pcap is delivered on the bus as capture.exported; the vault gated it).
    if (v.exported) {
        std::snprintf(buf, sizeof(buf), "exported %d B", v.lastPcapBytes);
        lv_label_set_text(exportLbl_, buf);
    } else {
        lv_label_set_text(exportLbl_, "");
    }
    lv_obj_align(exportLbl_, LV_ALIGN_TOP_MID, 0, kBarTop + kBarH + tk::kSpaceUnit * 8);
}

}  // namespace totem::ui
