#pragma once
// LVGL rendering of the Capture screen. Like the other *ScreenLvgl classes, this pulls in LVGL
// and is never unit-tested (verified by running the sim). It paints a CaptureScreenModel's
// CaptureView using the luxe-tactical tokens:
//   state header : "CAPTURING" in brass while capturing, "IDLE" in muted grey otherwise;
//   band/channel : "WI-FI 2.4  CH 6" / "BLE  CH 37" (muted until a capture has started);
//   frame count  : large readout of buffered frames;
//   buffer bar   : fill = buffered bytes vs the 2 MB CaptureBuffer budget (brass; warn-red
//                  once the buffer is above 90% full and the oldest records are being evicted);
//   export hint  : "EXPORT: hold crown" -- the export is Tier-3 and runs only through the
//                  Security-Vault crown-hold latch; after an export, the last pcap size shows.
//
// Rendering path mirrors SecurityScreenLvgl: LVGL objects on a content layer translated by
// scrollY, sharing the single LVGL display ShellLvgl created; setVisible() shows/hides it.
#include "core/ui/capture_screen_model.hpp"

struct _lv_obj_t;  // fwd-decl; the .cpp includes <lvgl.h>

namespace totem::ui {

class CaptureScreenLvgl {
public:
    // Builds a hidden full-screen layer on the active LVGL screen. Construct AFTER ShellLvgl
    // (which calls lv_init() and creates the display).
    CaptureScreenLvgl();

    // Update every widget from the view and offset the content vertically by scrollY px.
    // Call each frame while visible.
    void render(const CaptureScreenModel& m, int scrollY = 0);

    void setVisible(bool on);
    bool visible() const { return visible_; }

private:
    _lv_obj_t* root_ = nullptr;      // full-screen layer, shown/hidden as a unit
    _lv_obj_t* content_ = nullptr;   // everything below; translated by scrollY
    _lv_obj_t* title_ = nullptr;     // "CAPTURE" header in brass
    _lv_obj_t* stateLbl_ = nullptr;  // CAPTURING / IDLE
    _lv_obj_t* bandLbl_ = nullptr;   // band + channel
    _lv_obj_t* framesLbl_ = nullptr; // big frame count
    _lv_obj_t* framesCap_ = nullptr; // "FRAMES" caption
    _lv_obj_t* barTrack_ = nullptr;  // buffer-fill bar track
    _lv_obj_t* barFill_ = nullptr;   // buffer-fill bar fill
    _lv_obj_t* bufLbl_ = nullptr;    // "412 KB / 2048 KB"
    _lv_obj_t* hintLbl_ = nullptr;   // "EXPORT: hold crown"
    _lv_obj_t* exportLbl_ = nullptr; // last export size
    bool visible_ = false;
};

}  // namespace totem::ui
