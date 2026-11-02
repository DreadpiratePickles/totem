#pragma once

// Daily readiness score (0..100): fuses how resting HR, HRV (RMSSD) and skin temperature compare
// to the wearer's PersonalBaseline. Depends only on baseline.hpp.
//
// Formula (double math; every sub-score and the total are clamped to 0..100)
//   * !baseline.ready()                        -> -1 (warming up)
//   * any baseline getter == kNotReady         -> -1 (a channel was never seeded; cannot score)
//   hrvScore  = clamp(50 + (rmssd - baseline.hrv()) * kHrvGain, 0, 100)          higher HRV = better
//   hrScore   = clamp(50 - (restingHr - baseline.restingHr()) * kHrGain, 0, 100) lower HR   = better
//   tempScore = clamp(100 - |skinTempC - baseline.skinTempC()| * kTempGain, 0, 100)  closer = better
//   readiness = clamp(round(kHrvWeight*hrvScore + kHrWeight*hrScore + kTempWeight*tempScore), 0, 100)
//
// Constants
//   kHrvGain    = 2.0  points per ms of RMSSD       (+20 ms over baseline  = +40)
//   kHrGain     = 5.0  points per bpm               (+10 bpm over baseline = -50)
//   kTempGain   = 1.0  points per centi-degC        (0.5 degC = 50 centi off baseline = -50)
//   kHrvWeight  = 0.5, kHrWeight = 0.3, kTempWeight = 0.2   (sum 1.0)
//   kNeutral    = 60   score with all three vitals exactly at baseline:
//                      round(0.5*50 + 0.3*50 + 0.2*100) = 60. (HRV/HR sit mid-scale at baseline so
//                      they can move either way; temp is at its best when on baseline.)
//
// Skin temperature is in centi-degC (3650 = 36.50 C), matching PersonalBaseline.

#include "core/wellness/baseline.hpp"

namespace totem::wellness {

class ReadinessScore {
public:
    static constexpr double kHrvGain = 2.0;
    static constexpr double kHrGain = 5.0;
    static constexpr double kTempGain = 1.0;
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
