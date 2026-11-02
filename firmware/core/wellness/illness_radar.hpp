#pragma once

// Illness early-warning radar: fuses how far four live vitals have drifted, in the ADVERSE
// direction, from the personal baseline into a 0..100 score and a 3-state label.
//
// Per-signal contribution c in [0,1] (linear ramp, clamped; drift in the favourable direction -> 0):
//   resting HR   up   : +5 bpm over baseline -> 0.5, +10 bpm -> 1.0
//   HRV (RMSSD)  down : -20% vs baseline    -> 0.5, -40%    -> 1.0   (% of baseline HRV)
//   skin temp    up   : +30 centi-degC      -> 0.5, +60     -> 1.0   (0.3 / 0.6 degC)
//   respiration  up   : +3 brpm             -> 0.5, +6      -> 1.0
//
// score = round(100 * sum(w_i * c_i)), weights kWeightHr = kWeightHrv = kWeightTemp = kWeightResp
// = 0.25 (equal; they sum to 1).
//
// State bands: Normal < 25, Watch 25..59, Elevated >= 60.
//
// Safety: if the baseline is not ready, score is 0 and state Normal (nothing is computed against an
// unready baseline). A channel whose baseline is the kNotReady sentinel (never seeded), whose
// baseline HRV is <= 0 (HRV %-drop denominator), or whose live value is negative (invalid) contributes 0.

#include <cstdint>

#include "core/wellness/baseline.hpp"

namespace totem::wellness {

enum class IllnessState : uint8_t { Normal, Watch, Elevated };

class IllnessRadar {
public:
    static constexpr double kWeightHr = 0.25;
    static constexpr double kWeightHrv = 0.25;
    static constexpr double kWeightTemp = 0.25;
    static constexpr double kWeightResp = 0.25;
    static constexpr int kWatchScore = 25;
    static constexpr int kElevatedScore = 60;

    // Current instantaneous values (from VitalsWindow, passed by the service). skinTempC in centi-degC.
    void update(const PersonalBaseline& baseline, int hr, int rmssd, int skinTempC, int respiration);
    int score() const { return score_; }  // 0..100
    IllnessState state() const;           // Normal <25, Watch 25..59, Elevated >=60

private:
    int score_ = 0;
};

}  // namespace totem::wellness
