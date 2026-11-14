#pragma once
// LVGL rendering of the mesh conversation list. Like ShellLvgl, this is a UI header that
// pulls in LVGL and is never unit-tested (verified by running the sim). It paints a
// MeshScreenModel's rows using the luxe-tactical tokens:
//   verified contacts -> the warm-brass accent (a precious-metal mark == "trusted key");
//   unverified        -> a muted grey warn glyph prefix (no brass), so the eye maps
//                        "brass == verified" at a glance, exactly as the face maps
//                        "brass == current profile".
//
// Rendering path mirrors ShellLvgl: it owns LVGL objects on a content layer translated by
// scrollY (the crown scrolls the list). It shares the single LVGL display that ShellLvgl
// created; call setVisible() to show/hide this screen vs the watch face.
#include <vector>

#include "core/ui/mesh_screen_model.hpp"

struct _lv_obj_t;  // fwd-decl; the .cpp includes <lvgl.h>

namespace totem::ui {

class MeshScreenLvgl {
public:
    // Builds a hidden full-screen list layer on the active LVGL screen. Construct AFTER
    // ShellLvgl (which calls lv_init() and creates the display).
    MeshScreenLvgl();

    // Rebuild the visible rows from the model and offset the list vertically by scrollY px
    // (driven by the crown). Call each frame while visible.
    void render(const MeshScreenModel& m, int scrollY = 0);

    // Show or hide the whole mesh screen (the watch face is the other view).
    void setVisible(bool on);
    bool visible() const { return visible_; }

private:
    _lv_obj_t* root_ = nullptr;     // full-screen layer, shown/hidden as a unit
    _lv_obj_t* content_ = nullptr;  // holds the title + row cards; translated by scrollY
    _lv_obj_t* title_ = nullptr;    // "MESH" header in brass
    _lv_obj_t* footer_ = nullptr;   // pinned status, stays inside the bottom safe area
    _lv_obj_t* empty_ = nullptr;    // shown when there are no conversations yet
    std::vector<_lv_obj_t*> rowCards_;   // one card per rendered row
    std::vector<_lv_obj_t*> rowLabels_;  // label inside the matching card
    bool visible_ = false;
};

}  // namespace totem::ui
