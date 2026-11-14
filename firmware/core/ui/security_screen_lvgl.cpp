#include "core/ui/security_screen_lvgl.hpp"

#include <lvgl.h>

#include <algorithm>
#include <cstdio>

#include "core/ui/components.hpp"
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

constexpr int kLockTop = tk::kSpaceUnit * 6;
constexpr int kLockBodyW = 64;
constexpr int kLockBodyH = 48;
constexpr int kShackle = 44;
constexpr int kCardTop = kLockTop + 150;
constexpr int kCardH = 144;  // fits the "EXPIRES IN" caption + countdown + action label without crowding
constexpr int kCardW = tk::kScreenW - tk::kSpaceUnit * 5;  // 440 at 480w

}  // namespace

SecurityScreenLvgl::SecurityScreenLvgl() {
    lv_obj_t* scr = lv_screen_active();

    root_ = lv_obj_create(scr);
    lv_obj_remove_style_all(root_);
    lv_obj_set_size(root_, tk::kScreenW, tk::kScreenH);
    lv_obj_align(root_, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_set_style_bg_color(root_, lv_color_hex(tk::kBg), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);  // opaque: fully covers the screens below
    lv_obj_set_style_pad_all(root_, 0, 0);
    lv_obj_clear_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);  // starts hidden; face is the default view

    content_ = makeBox(root_);
    lv_obj_set_size(content_, tk::kScreenW, tk::kScreenH);
    lv_obj_align(content_, LV_ALIGN_TOP_LEFT, 0, 0);

    title_ = makeLabel(content_, tk::kSizeBody, tk::kAccent);
    lv_label_set_text(title_, "SECURITY");
    lv_obj_align(title_, LV_ALIGN_TOP_MID, 0, tk::kSpaceUnit * 2);

    // Padlock glyph: a body plus a shackle arc (top half of a ring) that sits on the body when
    // Locked and floats above it when Unlocked.
    lockShackle_ = lv_arc_create(content_);
    lv_obj_set_size(lockShackle_, kShackle, kShackle);
    lv_arc_set_rotation(lockShackle_, 180);
    lv_arc_set_bg_angles(lockShackle_, 0, 180);
    lv_arc_set_range(lockShackle_, 0, 100);
    lv_arc_set_value(lockShackle_, 0);
    lv_obj_remove_style(lockShackle_, nullptr, LV_PART_KNOB);
    lv_obj_remove_style(lockShackle_, nullptr, LV_PART_INDICATOR);
    lv_obj_clear_flag(lockShackle_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(lockShackle_, 7, LV_PART_MAIN);

    lockBody_ = makeBox(content_);
    lv_obj_set_size(lockBody_, kLockBodyW, kLockBodyH);
    lv_obj_align(lockBody_, LV_ALIGN_TOP_MID, 0, kLockTop + kShackle / 2 + 8);
    lv_obj_set_style_radius(lockBody_, 8, 0);
    lv_obj_set_style_bg_opa(lockBody_, LV_OPA_COVER, 0);

    trustLbl_ = makeLabel(content_, tk::kSizeBody, tk::kWarn);
    lv_label_set_text(trustLbl_, "LOCKED");
    lv_obj_align(trustLbl_, LV_ALIGN_TOP_MID, 0, kLockTop + kShackle / 2 + 8 + kLockBodyH + 10);

    // Armed-challenge card (hidden until a challenge is armed).
    card_ = tile(content_, (tk::kScreenW - kCardW) / 2, kCardTop, kCardW, kCardH, /*active=*/true);

    cardPrompt_ = makeLabel(card_, tk::kSizeLabel, tk::kAccent);
    lv_label_set_text(cardPrompt_, "HOLD CROWN TO CONFIRM");
    lv_obj_align(cardPrompt_, LV_ALIGN_TOP_MID, 0, tk::kSpaceUnit);

    cardAction_ = makeLabel(card_, tk::kSizeBody, tk::kTextHi);
    lv_label_set_long_mode(cardAction_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(cardAction_, kCardW - tk::kSpaceUnit * 4);
    lv_obj_set_style_text_align(cardAction_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(cardAction_, "");
    lv_obj_align(cardAction_, LV_ALIGN_TOP_MID, 0, tk::kSpaceUnit * 4);

    // Countdown readout (caption over the big seconds value); the value is child 1.
    cardCountBox_ = readout(card_, "EXPIRES IN", "0s", tk::kTypeDisplay);
    lv_obj_set_flex_align(cardCountBox_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(cardCountBox_, LV_ALIGN_BOTTOM_MID, 0, -tk::kSpaceUnit / 2);
    cardCount_ = lv_obj_get_child(cardCountBox_, 1);
    lv_obj_add_flag(card_, LV_OBJ_FLAG_HIDDEN);

    // Status rows below the card.
    const int rowsTop = kCardTop + kCardH + tk::kSpaceUnit * 2;
    cfgLbl_ = makeLabel(content_, tk::kSizeBody, tk::kTextLo);
    lv_obj_align(cfgLbl_, LV_ALIGN_TOP_MID, 0, rowsTop);
    sealedLbl_ = makeLabel(content_, tk::kSizeBody, tk::kTextHi);
    lv_obj_align(sealedLbl_, LV_ALIGN_TOP_MID, 0, rowsTop + tk::kSpaceUnit * 4);
    resultLbl_ = makeLabel(content_, tk::kSizeLabel, tk::kTextLo);
    lv_label_set_long_mode(resultLbl_, LV_LABEL_LONG_DOT);
    lv_obj_set_width(resultLbl_, kCardW);
    lv_obj_set_style_text_align(resultLbl_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(resultLbl_, LV_ALIGN_TOP_MID, 0, rowsTop + tk::kSpaceUnit * 8);
}

void SecurityScreenLvgl::setVisible(bool on) {
    visible_ = on;
    if (on)
        lv_obj_clear_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else
        lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

void SecurityScreenLvgl::render(const SecurityScreenModel& m, int scrollY) {
    const SecurityView& v = m.view();
    lv_obj_set_style_translate_y(content_, scrollY, 0);

    // Lock glyph + state: warn when Locked, brass when Unlocked.
    const bool unlocked = v.trust == 1;
    const uint32_t trustColor = unlocked ? tk::kAccent : tk::kWarn;
    lv_obj_set_style_bg_color(lockBody_, lv_color_hex(trustColor), 0);
    lv_obj_set_style_arc_color(lockShackle_, lv_color_hex(trustColor), LV_PART_MAIN);
    const int bodyTop = kLockTop + kShackle / 2 + 8;
    lv_obj_align(lockShackle_, LV_ALIGN_TOP_MID, 0, unlocked ? bodyTop - kShackle / 2 - 14 : bodyTop - kShackle / 2);
    lv_obj_set_style_text_color(trustLbl_, lv_color_hex(trustColor), 0);
    lv_label_set_text(trustLbl_, unlocked ? "UNLOCKED  ON WRIST" : "LOCKED  OFF WRIST");
    lv_obj_align(trustLbl_, LV_ALIGN_TOP_MID, 0, bodyTop + kLockBodyH + 10);

    char buf[96];

    // Armed challenge: restart the local countdown whenever a new token appears.
    if (v.challengeArmed) {
        if (trackedToken_ != v.challengeToken) {
            trackedToken_ = v.challengeToken;
            armedAtMs_ = lv_tick_get();
        }
        const long long elapsed = static_cast<long long>(lv_tick_get() - armedAtMs_);
        const long long remainMs = std::max<long long>(0, static_cast<long long>(v.ttlMs) - elapsed);
        std::snprintf(buf, sizeof(buf), "%lld.%llds", remainMs / 1000, (remainMs % 1000) / 100);
        lv_label_set_text(cardCount_, buf);
        lv_label_set_text(cardAction_, v.challengeAction.c_str());
        lv_obj_align(cardAction_, LV_ALIGN_TOP_MID, 0, tk::kSpaceUnit * 4);
        lv_obj_clear_flag(card_, LV_OBJ_FLAG_HIDDEN);
    } else {
        trackedToken_ = -1;
        lv_obj_add_flag(card_, LV_OBJ_FLAG_HIDDEN);
    }

    // Config seal indicator.
    lv_obj_set_style_text_color(cfgLbl_, lv_color_hex(v.configLocked ? tk::kAccent : tk::kTextLo), 0);
    lv_label_set_text(cfgLbl_, v.configLocked ? "CONFIG SEALED" : "config open");
    lv_obj_align(cfgLbl_, LV_ALIGN_TOP_MID, 0, kCardTop + kCardH + tk::kSpaceUnit * 2);

    std::snprintf(buf, sizeof(buf), "SEALED RECORDS  %d", v.sealedCount);
    lv_label_set_text(sealedLbl_, buf);
    lv_obj_align(sealedLbl_, LV_ALIGN_TOP_MID, 0, kCardTop + kCardH + tk::kSpaceUnit * 6);

    // Last result: brass for a commit, warn for a rejection.
    if (v.lastResult.empty()) {
        lv_label_set_text(resultLbl_, "");
    } else if (v.lastResult.rfind("committed:", 0) == 0) {
        lv_obj_set_style_text_color(resultLbl_, lv_color_hex(tk::kAccent), 0);
        std::snprintf(buf, sizeof(buf), "committed: %s", v.lastResult.c_str() + 10);
        lv_label_set_text(resultLbl_, buf);
    } else {
        lv_obj_set_style_text_color(resultLbl_, lv_color_hex(tk::kWarn), 0);
        std::snprintf(buf, sizeof(buf), "rejected: %s", rejectReasonText(v.lastRejectReason));
        lv_label_set_text(resultLbl_, buf);
    }
    lv_obj_align(resultLbl_, LV_ALIGN_TOP_MID, 0, kCardTop + kCardH + tk::kSpaceUnit * 10);
}

}  // namespace totem::ui
