#pragma once

// FallGait: fall detection and step cadence from accelerometer magnitude.
// Only SensorChannel::AccelMagMilliG samples are used; all timing comes from the sample's
// t_ms (injected clock, no wall clock).
//
// Timestamps are monotonic-safe: a sample older than the newest accel sample is dropped.
//
// Fall rule (v2, with post-impact confirmation): a sample < kFreeFallMilliG records a free-fall
// time; a later sample > kImpactMilliG within kImpactWindowMs opens a fall CANDIDATE (it does NOT
// latch immediately). The candidate is CONFIRMED -- fallDetected() -> true -- only after the wearer
// stays inactive (|a - kRestMilliG| <= kActivityDeltaMilliG) for kConfirmMs past the impact. Any
// post-impact motion beyond that band cancels the candidate (they got up / it was a false hit), so a
// lone slap-then-move no longer trips a fall. A lone dip, a lone ordinary impact (kImpactMilliG..kStrongImpactMilliG), or an impact before
// the dip is still not even a candidate. A very large impact (> kStrongImpactMilliG) opens a candidate
// even with no preceding dip (low-rate sampling can miss the dip); it needs exactly the same post-impact
// inactivity confirmation and is cancelled by the same motion. The latch stays until clearFall().
//
// Gait rule: a step is a below->above CROSSING of kStepThresholdMilliG with hysteresis: after a step
// the signal must drop below kStepReleaseMilliG before another crossing counts, and crossings closer
// than kMinStepIntervalMs to the previous step are ignored. A plateau or threshold jitter is ONE step.
// cadence() = steps whose timestamp lies within the last kCadenceWindowMs of the most
// recent accel sample, scaled to steps/min.
//
// NOTE (R4, deferred): the SOTA upgrade is a frequency-domain cadence (autocorrelation/FFT of the
// accel magnitude, gated by a locomotion classifier), more robust in free living. It is deferred
// because it needs the uniformly-sampled high-rate (>= 25 Hz) accel stream from the BHI260/360 hub
// -- the sim feeds sparse, irregular magnitude -- and that smart hub itself provides on-chip
// step/cadence, which supersedes an MCU-side estimator. The crossing counter is correct for the
// current sampling; this is a hardware-fed refinement, not fragile sim code.

#include <array>
#include <cstddef>
#include <cstdint>

#include "core/wellness/sample.hpp"

namespace totem::wellness {

class FallGait {
public:
    static constexpr int32_t kFreeFallMilliG = 400;        // |a| below this = free-fall dip
    static constexpr int32_t kImpactMilliG = 2500;         // |a| above this = impact
    static constexpr uint64_t kImpactWindowMs = 2000;      // max dip->impact gap for a fall
    static constexpr int32_t kStepThresholdMilliG = 1500;  // peak threshold for a step
    static constexpr uint64_t kCadenceWindowMs = 10000;    // cadence averaging window
    static constexpr int32_t kRestMilliG = 1000;           // |a| at rest (1 g)
    static constexpr int32_t kActivityDeltaMilliG = 300;   // |a - rest| above this = motion
    static constexpr uint64_t kConfirmMs = 5000;           // post-impact inactivity to confirm a fall
    // Design parameters (engineering choices, not from a published study):
    static constexpr int32_t kStrongImpactMilliG = 4000;   // |a| above this opens a candidate with NO free-fall dip
    static constexpr int32_t kStepReleaseMilliG = 1200;    // |a| must fall below this before the next step (hysteresis)
    static constexpr uint64_t kMinStepIntervalMs = 250;    // refractory period between steps (<= 4 steps/s)

    void onSample(const SensorSample& s);
    bool fallDetected() const { return fall_; }
    void clearFall() { fall_ = false; }
    int cadence() const;  // steps per minute over the recent window
    uint32_t steps() const { return steps_; }
    // Peak impact magnitude (milli-g) of the most recent fall candidate (what onFall should report).
    int32_t lastImpactMilliG() const { return impactMag_; }

private:
    static constexpr std::size_t kRing = 64;

    bool fall_ = false;
    bool haveDip_ = false;
    uint64_t dipT_ = 0;
    bool candidate_ = false;  // impact seen after a dip, awaiting post-impact confirmation
    uint64_t impactT_ = 0;
    int32_t impactMag_ = 0;  // peak |a| of the candidate's impact
    bool above_ = false;  // armed-off: above the step threshold and not yet released below kStepReleaseMilliG
    bool haveStep_ = false;
    uint64_t lastStepT_ = 0;
    bool haveT_ = false;  // lastT_ valid
    uint32_t steps_ = 0;
    uint64_t lastT_ = 0;
    std::array<uint64_t, kRing> stepT_{};  // recent step timestamps (ring)
    std::size_t head_ = 0;                 // next write index
    std::size_t count_ = 0;                // valid entries (<= kRing)
};

}  // namespace totem::wellness
