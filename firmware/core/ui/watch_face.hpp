#pragma once
// Watch-face presentation model. Pure data + bus binding -- NO LVGL here (so the unit
// test links without a display). ShellLvgl renders a FaceModel; this type only decides
// WHAT to show, never how to draw it.
//
// Binding (WatchFace::onEvent):
//   topic "time.tick"     -> timeHHMM    = data.as<std::string>()  (e.g. "07:42")
//   topic "power.profile" -> profileName = data.as<std::string>()  (e.g. "Expedition")
//   topic "power.hours"   -> hoursLeft   = int (additive; optional, never breaks above)
//   topic "power.battery" -> batteryPct  = int (additive; optional)
// Unknown topics and type mismatches are ignored, leaving the model unchanged.
#include <string>

#include "core/bus/event.hpp"

namespace totem::ui {

// Everything the watch face shows, as plain values.
struct FaceModel {
    std::string timeHHMM = "--:--";
    int batteryPct = 100;
    std::string profileName = "Daily";
    int hoursLeft = 0;
};

// Subscribe WatchFace::onEvent to the bus topics above; read model() each frame.
class WatchFace {
public:
    void onEvent(const ferrum::Event& e);
    const FaceModel& model() const { return model_; }

private:
    FaceModel model_;
};

}  // namespace totem::ui
