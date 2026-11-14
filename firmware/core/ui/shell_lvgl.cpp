#include "core/ui/shell_lvgl.hpp"

#include <lvgl.h>

#include <cstdint>
#include <cstdio>

#include "core/ui/tokens.hpp"

namespace totem::ui {
namespace {

namespace tk = totem::ui::tokens;

// LVGL flush: copy the rendered RGB565 rectangle into the board framebuffer via the HAL.
// user_data on the display holds the hal::IBoard*.
void flushCb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
    auto* board = static_cast<hal::IBoard*>(lv_display_get_user_data(disp));
    const int w = area->x2 - area->x1 + 1;
    const int h = area->y2 - area->y1 + 1;
    board->display().flush(reinterpret_cast<const uint16_t*>(px_map), area->x1, area->y1, w, h);
    lv_display_flush_ready(disp);
}

// Map a token point-size to the nearest enabled built-in Montserrat font.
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

}  // namespace

ShellLvgl::ShellLvgl(hal::IBoard& board) : board_(board) {
    lv_init();

    const int w = board_.display().width();
    const int h = board_.display().height();

    lv_display_t* disp = lv_display_create(w, h);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_user_data(disp, &board_);
    lv_display_set_flush_cb(disp, flushCb);

    // Partial render buffer: a horizontal band of the panel (RGB565 = 2 bytes/px).
    // Sized for the design-system panel width (tokens::kScreenW, the 480 px square AMOLED), so the
    // band always holds at least one full-width row of the panel.
    static constexpr int kMaxWidth = tk::kScreenW;
    static constexpr int kBandRows = 120;
    alignas(4) static uint8_t buf[kMaxWidth * kBandRows * 2];
    lv_display_set_buffers(disp, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);

    // Luxe-tactical field: deep black, fully opaque.
    lv_obj_t* scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(tk::kBg), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(scr, 0, 0);

    // Rounded bezel so the square face reads as a watch, not a phone screen.
    {
        lv_obj_t* frame = lv_obj_create(scr);
        lv_obj_remove_style_all(frame);
        lv_obj_clear_flag(frame, LV_OBJ_FLAG_SCROLLABLE);
        const int inset = 10;
        lv_obj_set_size(frame, tk::kScreenW - inset * 2, tk::kScreenH - inset * 2);
        lv_obj_align(frame, LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_style_radius(frame, tk::kCornerRadius, 0);
        lv_obj_set_style_border_width(frame, tk::kStrokeThin, 0);
        lv_obj_set_style_border_color(frame, lv_color_hex(tk::kAccent), 0);
        lv_obj_set_style_border_opa(frame, LV_OPA_30, 0);
        lv_obj_set_style_bg_opa(frame, LV_OPA_TRANSP, 0);
    }

    // A transparent full-screen content layer so the crown can translate the whole face.
    content_ = lv_obj_create(scr);
    lv_obj_remove_style_all(content_);
    lv_obj_set_size(content_, w, h);
    lv_obj_align(content_, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_clear_flag(content_, LV_OBJ_FLAG_SCROLLABLE);

    // Static layout; render() only mutates the text and the vertical offset.
    profileLabel_ = makeLabel(content_, tk::kTypeLabel, tk::kAccent);
    lv_obj_align(profileLabel_, LV_ALIGN_CENTER, 0, -(tk::kSpaceUnit * 10));

    timeLabel_ = makeLabel(content_, tk::kTypeDisplay, tk::kTextHi);
    lv_obj_align(timeLabel_, LV_ALIGN_CENTER, 0, -(tk::kSpaceUnit * 2));

    hoursLabel_ = makeLabel(content_, tk::kTypeBody, tk::kTextLo);
    lv_obj_align(hoursLabel_, LV_ALIGN_CENTER, 0, tk::kSpaceUnit * 7);

    batteryLabel_ = makeLabel(content_, tk::kTypeBody, tk::kTextLo);
    lv_obj_align(batteryLabel_, LV_ALIGN_TOP_MID, 0, tk::kSpaceUnit * 6);
}

void ShellLvgl::render(const FaceModel& m, int scrollY) {
    lv_obj_set_style_translate_y(content_, scrollY, 0);
    lv_label_set_text(timeLabel_, m.timeHHMM.c_str());
    lv_label_set_text(profileLabel_, m.profileName.c_str());

    char buf[32];
    std::snprintf(buf, sizeof(buf), "%dh left", m.hoursLeft);
    lv_label_set_text(hoursLabel_, buf);

    std::snprintf(buf, sizeof(buf), "%d%%", m.batteryPct);
    lv_label_set_text(batteryLabel_, buf);
}

}  // namespace totem::ui
