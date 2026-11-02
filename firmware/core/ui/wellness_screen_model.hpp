#pragma once
// Wellness screen presentation model: folds the wellness.* bus events into one WellnessView.
// Pure data + bus binding -- NO LVGL here (so the unit test links without a display,
// preserving the Phase-0 boundary). WellnessScreenLvgl renders; this type only decides WHAT to
// show, never how to draw it.
//
// Binding (WellnessScreenModel::onEvent) -- it consumes the EXACT ferrum::Value::Map payloads
// WellnessService publishes (see core/services/wellness_service.hpp; ALL ints are int64):
//
//   topic "wellness.vitals"    { "hr", "spo2", "resp", "rmssd", "skinTempC": int }
//       -> hr bpm, spo2 %, resp breaths/min, rmssd ms, skinTempC centi-degC (3650 = 36.50 C).
//          A channel with no current value arrives as 0.
//   topic "wellness.readiness" { "score": int }               0..100, -1 = warming up
//   topic "wellness.illness"   { "score": int, "state": int } state 0 Normal / 1 Watch / 2 Elevated
//   topic "wellness.strain"    { "coreTempC": int, "psi": int }  centi-degC (estimated), psi x10
//   topic "wellness.fall"      { "accelMilliG": int }          -> fallActive = true (latched until
//                                                                clearFall(), the UI dismiss)
//
// A payload that is not a map, lacks a key, has a non-int value, or carries an out-of-range
// illness state is ignored whole (the view is never half-updated).
#include "core/bus/event.hpp"

namespace totem::ui {

struct WellnessView {
    int readiness = -1;  // -1 warming up
    int hr = 0, spo2 = 0, resp = 0, rmssd = 0, skinTempC = 0;
    int illnessScore = 0, illnessState = 0;  // state 0/1/2
    int coreTempC = 0, psi = 0;              // centi-degC (estimated), psi x10
    bool fallActive = false;
};

// Subscribe onEvent to the five "wellness.*" topics; read view() each frame.
class WellnessScreenModel {
public:
    void onEvent(const ferrum::Event& e);
    const WellnessView& view() const { return view_; }
    // UI dismiss of the fall banner.
    void clearFall() { view_.fallActive = false; }

private:
    WellnessView view_;
};

}  // namespace totem::ui
