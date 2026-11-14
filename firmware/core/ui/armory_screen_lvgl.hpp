#pragma once
// LVGL rendering of the Armory screen. Like MeshScreenLvgl, this is a UI header that pulls in
// LVGL and is never unit-tested (verified by running the sim). It paints an ArmoryScreenModel
// using the luxe-tactical tokens:
//   toggle strip : six tiles; an ENABLED tile is filled with the brass accent (kAccent) with
//                  black text, a disabled tile is an outlined muted-grey cell;
//   detection feed: one row per detection, most-recent-first -- a muted warn glyph prefix for
//                  Camera / Bodycam hits, the label, hit count, and a small rssi bar.
//
// Rendering path mirrors MeshScreenLvgl: it owns LVGL objects on a content layer translated by
// scrollY (the crown scrolls the screen). It shares the single LVGL display that ShellLvgl
// created; call setVisible() to show/hide this screen over the face / mesh screens.
#include <vector>

#include "core/ui/armory_screen_model.hpp"

struct _lv_obj_t;  // fwd-decl; the .cpp includes <lvgl.h>

namespace totem::ui {

class ArmoryScreenLvgl {
public:
    // Builds a hidden full-screen layer on the active LVGL screen. Construct AFTER ShellLvgl
    // (which calls lv_init() and creates the display).
    ArmoryScreenLvgl();

    // Rebuild the tiles + feed from the model and offset the content vertically by scrollY px
    // (driven by the crown). Call each frame while visible.
    void render(const ArmoryScreenModel& m, int scrollY = 0);

    void setVisible(bool on);
    bool visible() const { return visible_; }

private:
    struct FeedRow {
        _lv_obj_t* glyph = nullptr;  // muted warn glyph (Camera / Bodycam only)
        _lv_obj_t* label = nullptr;  // label + hits
        _lv_obj_t* bar = nullptr;    // rssi strength bar
    };

    _lv_obj_t* root_ = nullptr;     // full-screen layer, shown/hidden as a unit
    _lv_obj_t* content_ = nullptr;  // title + tiles + feed; translated by scrollY
    _lv_obj_t* title_ = nullptr;    // "ARMORY" header in brass
    _lv_obj_t* footer_ = nullptr;   // pinned status inside the bottom safe area
    _lv_obj_t* empty_ = nullptr;    // shown when the feed is empty
    _lv_obj_t* tileBox_[7] = {};    // one cell per submode
    _lv_obj_t* tileLbl_[7] = {};
    std::vector<FeedRow> feed_;     // grown as needed, reused across frames
    bool visible_ = false;
};

}  // namespace totem::ui
