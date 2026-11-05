#pragma once

// Daily readiness score (0..100): fuses how resting HR, HRV (RMSSD) and skin temperature compare
// to the wearer's PersonalBaseline. Depends only on baseline.hpp.
//
// Formula (double math; every sub-score and the total are clamped to 0..100). Deviations are
// measured in the wearer's OWN baseline standard deviations (z-scores), not raw units -- so a given
// HRV change means the same thing whether the wearer's baseline RMSSD is 30 ms or 100 ms.
//   * !baseline.ready()                   -> -1 (warming up)
//   * any baseline getter == kNotReady    -> -1 (a channel was never seeded; cannot score)
//   zHr   = (restingHr - baseline.restingHr()) / sd_hr    hrScore   = clamp(50 - zHr * kZGain)
//   zHrv  = (rmssd     - baseline.hrv())       / sd_hrv   hrvScore  = clamp(50 + zHrv * kZGain)
//   zTemp = (skinTempC - baseline.skinTempC()) / sd_temp  tempScore = clamp(100 - |zTemp| * kZGain)
//   readiness = clamp(round(kHrvWeight*hrvScore + kHrWeight*hrScore + kTempWeight*tempScore))
//
// Each sd is the wearer's baseline SD, floored at kFloor* when unknown or too small. The floors are
// set so a flat baseline (SD 0) reproduces the previous raw-unit gains exactly (floor = kZGain/gain:
// +10 bpm -> -50, +20 ms -> +40, 0.5 degC -> -50), making this a strict superset.
//   kZGain = 15 points per SD; kHrvWeight = 0.5, kHrWeight = 0.3, kTempWeight = 0.2 (sum 1.0).
//   kNeutral = 60: all three at baseline -> round(0.5*50 + 0.3*50 + 0.2*100). HRV/HR sit mid-scale
//   at baseline (can move either way); temp is at its best on baseline.
//
// Skin temperature is in centi-degC (3650 = 36.50 C), matching PersonalBaseline.

#include "core/wellness/baseline.hpp"

namespace totem::wellness {

class ReadinessScore {
public:
    static constexpr double kHrvGain = 2.0;  // retained to document the flat-baseline equivalence
    static constexpr double kHrGain = 5.0;
    static constexpr double kTempGain = 1.0;
    // z-score tuning (personal-SD): kZGain points per baseline SD. Floors = kZGain/gain, so a flat
    // baseline reproduces the raw-unit gains above exactly.
    static constexpr double kZGain = 15.0;
    static constexpr double kFloorHr = kZGain / kHrGain;      // 3.0 bpm
    static constexpr double kFloorHrv = kZGain / kHrvGain;    // 7.5 ms
    static constexpr double kFloorTemp = kZGain / kTempGain;  // 15 centi-degC (0.15 degC)
    static constexpr double kHrvWeight = 0.5;
    static constexpr double kHrWeight = 0.3;
    static constexpr double kTempWeight = 0.2;
    static constexpr int kNeutral = 60;
    static constexpr int kWarmingUp = -1;

    // Returns -1 if !baseline.ready() (or a baseline channel is unseeded); else a 0..100 readiness.
    // skinTempC in centi-degC.
    int compute(const PersonalBaseline& baseline, int restingHr, int rmssd, int skinTempC) const;
};

}  // namespace totem::wellness
