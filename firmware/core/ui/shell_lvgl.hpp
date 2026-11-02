#pragma once
// LVGL rendering of the watch face. This is the ONLY UI header that pulls in LVGL; it is
// never unit-tested (verified by running the sim). It owns the LVGL display + the label
// objects and paints a FaceModel using the luxe-tactical tokens.
//
// Rendering path (per the controller's ruling):
//   LVGL draws RGB565 -> flush_cb -> hal::IDisplay::flush() into the SimBoard
//   framebuffer -> the caller (main_sim) uploads that framebuffer to an SDL texture and
//   presents it. RGB565 matches the IDisplay::flush(const uint16_t*) contract exactly.
#include "core/hal/hal.hpp"
#include "core/ui/watch_face.hpp"

struct _lv_obj_t;  // fwd-decl; the .cpp includes <lvgl.h>

namespace totem::ui {

class ShellLvgl {
public:
    // Initialises LVGL, creates an RGB565 display whose flush_cb writes into
    // board.display(), and builds the static face layout. Call once.
    explicit ShellLvgl(hal::IBoard& board);

    // Push the model's values into the labels, and offset the whole face vertically by
    // scrollY px (driven by the crown). Call each frame before driving LVGL's timer
    // handler.
    void render(const FaceModel& m, int scrollY = 0);

private:
    hal::IBoard& board_;
    _lv_obj_t* content_ = nullptr;       // holds all labels; translated by scrollY
    _lv_obj_t* timeLabel_ = nullptr;     // large centred HH:MM
    _lv_obj_t* profileLabel_ = nullptr;  // small brass profile marker
    _lv_obj_t* hoursLabel_ = nullptr;    // "Nh left"
    _lv_obj_t* batteryLabel_ = nullptr;  // "NN%"
};

}  // namespace totem::ui
