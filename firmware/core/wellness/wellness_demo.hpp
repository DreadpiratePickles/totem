#pragma once

// Sim-only demo scenario generator for the Wellness screen. Feeds a SimSensorSource with
// synthetic body-sensor bursts so the sim can show a healthy / illness / heat / fall story
// without hardware. LVGL-free (unit-tested through the live-service model test).
//
// It owns a VIRTUAL clock: each step() advances it by the step's dt and injects that step's
// samples stamped with it. The caller must tick WellnessService with now() (not the wall
// clock) so sample time and tick time share one timebase, as the service requires. A burst is
// a queue of steps; call step() once per frame (or in a loop) until it returns false.

#include <cstdint>
#include <deque>

#include "core/wellness/fall_gait.hpp"
#include "core/wellness/sim_sensor_source.hpp"

namespace totem::wellness {

enum class DemoScenario : uint8_t {
    Healthy,  // 25 resting ticks at nominal vitals: warms the baseline, readiness appears
    Illness,  // (warm if needed) then a jump + raised HR/temp/resp, lowered HRV: radar -> Elevated
    Heat,     // rising HR under load over ~5 virtual minutes: core-temp estimate + PSI climb
    Fall,     // free-fall dip then impact: fall event + buzz
};

class WellnessDemo {
public:
    explicit WellnessDemo(SimSensorSource& src) : src_(src) {}

    // Queue a scenario. `baselineReady` lets Illness skip the warm-up when already warmed.
    void start(DemoScenario s, bool baselineReady);

    // Inject the next queued step. Returns false when the queue was already empty (nothing done).
    bool step();

    bool busy() const { return !queue_.empty(); }
    uint64_t now() const { return now_; }

private:
    struct Step {
        uint64_t dt;
        int hr, temp, resp, rrLo, rrHi, accel;
        bool fall;
    };
    void vitals_(uint64_t dt, int hr, int temp, int resp, int rrLo, int rrHi, int accel);

    SimSensorSource& src_;
    std::deque<Step> queue_;
    uint64_t now_ = 1000;
};

inline void WellnessDemo::vitals_(uint64_t dt, int hr, int temp, int resp, int rrLo, int rrHi, int accel) {
    queue_.push_back(Step{dt, hr, temp, resp, rrLo, rrHi, accel, false});
}

inline void WellnessDemo::start(DemoScenario s, bool baselineReady) {
    switch (s) {
        case DemoScenario::Healthy:
            for (int i = 0; i < 25; ++i) vitals_(1000, 60, 3650, 14, 800, 840, 1000);
            break;
        case DemoScenario::Illness:
            if (!baselineReady)
                for (int i = 0; i < 25; ++i) vitals_(1000, 60, 3650, 14, 800, 840, 1000);
            // The first adverse step jumps 70 s ahead so the healthy readings age out of the
            // 60 s vitals window; the rest follow at 1 Hz.
            vitals_(70000, 80, 3750, 24, 800, 810, 1600);
            for (int i = 0; i < 7; ++i) vitals_(1000, 80, 3750, 24, 800, 810, 1600);
            break;
        case DemoScenario::Heat:
            // Active (accel 1800 -> not "resting", so the baseline is not trained on it).
            // ECTemp updates ~1/min of virtual time, so steps are 10 s apart.
            for (int i = 0; i < 30; ++i) vitals_(10000, 110 + i * 2, 3700, 22, 800, 810, 1800);
            break;
        case DemoScenario::Fall:
            queue_.push_back(Step{1000, 0, 0, 0, 0, 0, 0, true});
            break;
    }
}

inline bool WellnessDemo::step() {
    if (queue_.empty()) return false;
    const Step st = queue_.front();
    queue_.pop_front();
    now_ += st.dt;
    if (st.fall) {
        src_.inject(SensorChannel::AccelMagMilliG, 300, now_);         // free-fall dip (< 400)
        src_.inject(SensorChannel::AccelMagMilliG, 3200, now_ + 300);  // impact (> 2500) -> candidate
        // Post-impact: lying still through the v2 confirmation window confirms the fall.
        src_.inject(SensorChannel::AccelMagMilliG, 1000, now_ + 1300);
        src_.inject(SensorChannel::AccelMagMilliG, 1000, now_ + 300 + FallGait::kConfirmMs);
        now_ += 300 + FallGait::kConfirmMs;
        return true;
    }
    src_.inject(SensorChannel::HeartRate, st.hr, now_);
    src_.inject(SensorChannel::Spo2, 98, now_);
    src_.inject(SensorChannel::Respiration, st.resp, now_);
    src_.inject(SensorChannel::SkinTempC, st.temp, now_);
    src_.inject(SensorChannel::RrInterval, st.rrLo, now_);
    src_.inject(SensorChannel::RrInterval, st.rrHi, now_);
    src_.inject(SensorChannel::AccelMagMilliG, st.accel, now_);
    return true;
}

}  // namespace totem::wellness
