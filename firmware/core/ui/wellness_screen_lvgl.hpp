#pragma once
// LVGL rendering of the Wellness screen. Like Mesh/ArmoryScreenLvgl, this is a UI header that
// pulls in LVGL and is never unit-tested (verified by running the sim). It paints a
// WellnessScreenModel's WellnessView using the luxe-tactical tokens:
//   readiness ring : the hero -- a brass arc whose sweep is the 0..100 score, with the number
//                    inside; "--" and an empty ring while warming up (readiness == -1);
//   vitals tiles   : HR / SpO2 / RESP / HRV in a 2x2 grid of outlined cells;
//   illness chip   : muted until state >= 1 ("WATCH", brass), "ELEVATED" in the warn accent at
//                    state 2 (a warm red -- the only non-brass colour on the screen);
//   strain readout : core temp in deg C with an "est." mark, plus PSI (one decimal);
//   fall banner    : a warn-accent bar across the top while view.fallActive.
//
// Rendering path mirrors ArmoryScreenLvgl: it owns LVGL objects on a content layer translated
// by scrollY (the crown scrolls the screen) and shares the single LVGL display ShellLvgl
// created; setVisible() shows/hides it over the face / mesh / armory screens.
#include "core/ui/wellness_screen_model.hpp"

struct _lv_obj_t;  // fwd-decl; the .cpp includes <lvgl.h>

namespace totem::ui {

class WellnessScreenLvgl {
public:
    // Builds a hidden full-screen layer on the active LVGL screen. Construct AFTER ShellLvgl
    // (which calls lv_init() and creates the display).
    WellnessScreenLvgl();

    // Update every widget from the view and offset the content vertically by scrollY px.
    // Call each frame while visible.
    void render(const WellnessScreenModel& m, int scrollY = 0);

    void setVisible(bool on);
    bool visible() const { return visible_; }

private:
    _lv_obj_t* root_ = nullptr;     // full-screen layer, shown/hidden as a unit
    _lv_obj_t* content_ = nullptr;  // everything below; translated by scrollY
    _lv_obj_t* title_ = nullptr;    // "WELLNESS" header in brass
    _lv_obj_t* ring_ = nullptr;     // readiness arc
    _lv_obj_t* ringVal_ = nullptr;  // score / "--" inside the ring
    _lv_obj_t* ringCap_ = nullptr;  // "READINESS" caption
    _lv_obj_t* tileBox_[4] = {};    // HR / SpO2 / RESP / HRV
    _lv_obj_t* tileVal_[4] = {};
    _lv_obj_t* tileCap_[4] = {};
    _lv_obj_t* chip_ = nullptr;     // illness chip
    _lv_obj_t* chipLbl_ = nullptr;
    _lv_obj_t* strain_ = nullptr;   // "core 38.1 C est. | PSI 5.7"
    _lv_obj_t* banner_ = nullptr;   // fall banner (hidden unless fallActive)
    _lv_obj_t* bannerLbl_ = nullptr;
    bool visible_ = false;
};

}  // namespace totem::ui
