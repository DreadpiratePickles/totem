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

// ---------------------------------------------------------------------------------------------
// IllnessTrend (W-4): nightly z-scores against the personal NIGHTLY baseline, accumulated across
// nights by a one-sided CuSum per channel. A wellness indicator, not a diagnosis.
//
//   z_c      = adverse z-score of the night (NightlyBaseline::adverseZ, computed BEFORE learning it)
//   S_c      = min(kCusumCap, max(0, S_c + z_c - kSlack))   (Page's one-sided CuSum, adverse direction
//                                                only, capped)
//   alarm()  = any channel's S_c >= kAlarmH     (kSlack = 0.5, kAlarmH = 4.0: the conventional k and h
//                                                in SD units; engineering defaults, not tuned to data)
//
// Cap: without one, a long illness would leave the alarm on for months after recovery. kCusumCap is set
// so that, however long the illness, kMaxClearNights nights exactly at baseline clear the alarm (each such
// night takes kSlack off). kMaxClearNights equals the freeze bound: both say "two weeks at most".
//
// Freeze: the baseline does NOT learn from an ill night, so an illness does not become the new normal.
// onNight(night) decides that from the night itself (the live IllnessRadar state cannot: see below).
// A night is ill when any of these holds for its z-scores against the baseline before it:
//   - one channel reaches kFreezeZ
//   - at least kFreezeJointChannels channels reach kFreezeJointZ
//   - a channel whose CuSum is in alarm (this night included) rose again tonight (z_c > kSlack); this is
//     what stops a slow rise. A recovered night does not push the CuSum, so it is learned again at once
//     even while the alarm is still decaying.
// kFreezeZ, kFreezeJointZ, kFreezeJointChannels, kCusumCap and kMaxClearNights are engineering choices,
// not values from a published study.
// onNight(night, state) lets a caller supply the decision instead (not Normal = ill).
// The freeze is bounded: after kMaxFreezeNights consecutive frozen nights the baseline resumes learning
// (so it cannot stick forever); the freeze counter resets as soon as a night that is not ill is seen.
// The CuSum keeps accumulating while frozen. Until a channel's nightly baseline is ready (kMinNights
// nights of that channel) its z is 0 and its CuSum does not grow.
//
// Why not the live state: PersonalBaseline moves by kAlpha = 0.05 per resting tick (about 20 s at 1 Hz),
// so overnight it absorbs an illness within about a minute and IllnessRadar is back to Normal long before
// the night closes. The live radar flags a CHANGE against the last minute; only this trend compares
// against earlier nights.
// ---------------------------------------------------------------------------------------------
class IllnessTrend {
public:
    static constexpr double kSlack = 0.5;
    static constexpr double kAlarmH = 4.0;
    static constexpr int kMaxFreezeNights = 14;
    static constexpr double kFreezeZ = 3.0;         // one channel this far out (SD units): ill night
    static constexpr double kFreezeJointZ = 2.0;    // or several channels this far out ...
    static constexpr int kFreezeJointChannels = 2;  // ... at least this many
    static constexpr int kMaxClearNights = 14;      // baseline nights that clear any alarm
    static constexpr double kCusumCap = kAlarmH + kSlack * (kMaxClearNights - 1);

    void onNight(const NightSummary& night);                      // judges the night itself
    void onNight(const NightSummary& night, IllnessState state);  // caller decides: not Normal = ill
    double cusum(NightChannel c) const { return s_[static_cast<std::size_t>(c)]; }
    bool alarm() const;
    bool frozen() const { return lastFrozen_; }  // the most recent night was not learned
    int freezeNights() const { return freezeNights_; }
    const NightlyBaseline& baseline() const { return base_; }
    void reset();

private:
    using Z = std::array<double, kNightChannels>;
    Z accumulate_(const NightSummary& night);  // z before learning the night; advances the CuSum
    void learn_(const NightSummary& night, bool ill);

    NightlyBaseline base_;
    std::array<double, kNightChannels> s_{};
    int freezeNights_ = 0;
    bool lastFrozen_ = false;
};

}  // namespace totem::wellness
