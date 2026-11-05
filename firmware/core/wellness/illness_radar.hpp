#pragma once

// Illness early-warning radar: fuses how far four live vitals have drifted, in the ADVERSE
// direction, from the personal baseline into a 0..100 score and a 3-state label.
//
// Per-signal contribution c in [0,1] is a PERSONAL-SD z-score, not a fixed absolute threshold
// (the audit's top wellness gap): c = ramp(z / kZFull), where z is the adverse deviation measured in
// the wearer's OWN baseline standard deviations. A +5 bpm rise is alarming for someone whose resting
// HR barely varies and unremarkable for someone whose HR swings daily.
//   resting HR / skin temp / respiration : z = (live - baseline) / sd   (adverse = up)
//   HRV (RMSSD)                            : z = (baseline - live) / sd   (adverse = down)
// kZFull = 3.0: a 3-SD adverse deviation is a full (1.0) contribution; 1.5 SD -> 0.5.
//
// When the baseline SD is unknown or below a physiological floor (kFloor*), the floor is used. The
// floors are set so a perfectly-flat baseline (SD = 0) reproduces the PREVIOUS fixed thresholds
// exactly (+10 bpm / +0.6 degC / +6 brpm / -16 ms HRV -> full), making this a strict superset:
// adaptive for a variable wearer, unchanged for a flat one.
//
// score = round(100 * sum(w_i * c_i)), weights kWeightHr = kWeightHrv = kWeightTemp = kWeightResp
// = 0.25 (equal; they sum to 1). State bands: Normal < 25, Watch 25..59, Elevated >= 60.
//
// Safety: an unready baseline -> score 0 / Normal. A channel whose baseline is kNotReady (never
// seeded) or whose live value is negative (invalid) contributes 0; the SD floor prevents any
// division blow-up.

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

    // z-score tuning. kZFull: a 3-SD adverse deviation is a full contribution. The SD floors are set
    // so a flat baseline (SD 0) reproduces the old fixed thresholds (10 bpm / 16 ms / 60 centi-degC /
    // 6 brpm each map to z = 3).
    static constexpr double kZFull = 3.0;
    static constexpr double kFloorHr = 10.0 / 3.0;    // ~3.33 bpm
    static constexpr double kFloorHrv = 16.0 / 3.0;   // ~5.33 ms
    static constexpr double kFloorTemp = 60.0 / 3.0;  // 20 centi-degC (0.2 degC)
    static constexpr double kFloorResp = 6.0 / 3.0;   // 2 brpm

    // Current instantaneous values (from VitalsWindow, passed by the service). skinTempC in centi-degC.
    void update(const PersonalBaseline& baseline, int hr, int rmssd, int skinTempC, int respiration);
    int score() const { return score_; }  // 0..100
    IllnessState state() const;           // Normal <25, Watch 25..59, Elevated >=60

private:
    int score_ = 0;
};

}  // namespace totem::wellness
