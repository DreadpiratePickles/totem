#pragma once
// LVGL rendering of the Security screen. Like the other *ScreenLvgl classes, this pulls in LVGL
// and is never unit-tested (verified by running the sim). It paints a SecurityScreenModel's
// SecurityView using the luxe-tactical tokens:
//   lock glyph + state : a drawn padlock (shackle seated when Locked, lifted when Unlocked) and
//                        "LOCKED" in the warn accent / "UNLOCKED" in brass;
//   challenge card     : only while challengeArmed -- a live countdown (seconds, counted down
//                        from the event's ttlMs on the LVGL tick clock) and the prompt
//                        "HOLD CROWN TO CONFIRM" over the NAMED action, so what the crown-hold
//                        authorises is always visible;
//   config indicator   : "CONFIG SEALED" (brass) / "config open" (muted);
//   sealed count       : "SEALED RECORDS n";
//   last result        : "committed: <action>" (brass) / "rejected: <reason>" (warn).
//
// Rendering path mirrors WellnessScreenLvgl: LVGL objects on a content layer translated by
// scrollY, sharing the single LVGL display ShellLvgl created; setVisible() shows/hides it.
#include "core/ui/security_screen_model.hpp"

struct _lv_obj_t;  // fwd-decl; the .cpp includes <lvgl.h>

namespace totem::ui {

class SecurityScreenLvgl {
public:
    // Builds a hidden full-screen layer on the active LVGL screen. Construct AFTER ShellLvgl
    // (which calls lv_init() and creates the display).
    SecurityScreenLvgl();

    // Update every widget from the view and offset the content vertically by scrollY px.
    // Call each frame while visible.
    void render(const SecurityScreenModel& m, int scrollY = 0);

    void setVisible(bool on);
    bool visible() const { return visible_; }

private:
    _lv_obj_t* root_ = nullptr;      // full-screen layer, shown/hidden as a unit
    _lv_obj_t* content_ = nullptr;   // everything below; translated by scrollY
    _lv_obj_t* title_ = nullptr;     // "SECURITY" header in brass
    _lv_obj_t* lockBody_ = nullptr;  // padlock body
    _lv_obj_t* lockShackle_ = nullptr;
    _lv_obj_t* trustLbl_ = nullptr;  // LOCKED / UNLOCKED
    _lv_obj_t* card_ = nullptr;      // armed-challenge card (hidden unless challengeArmed)
    _lv_obj_t* cardCountBox_ = nullptr; // countdown readout container (caption + value)
    _lv_obj_t* cardCount_ = nullptr; // countdown seconds (the readout's value label)
    _lv_obj_t* cardPrompt_ = nullptr;
    _lv_obj_t* cardAction_ = nullptr;
    _lv_obj_t* cfgLbl_ = nullptr;
    _lv_obj_t* sealedLbl_ = nullptr;
    _lv_obj_t* resultLbl_ = nullptr;
    bool visible_ = false;
    // Countdown bookkeeping: remaining = ttlMs - (lv_tick_get() - armedAtMs_), restarted
    // whenever a different challenge token is seen.
    long long trackedToken_ = -1;
    unsigned armedAtMs_ = 0;
};

}  // namespace totem::ui
