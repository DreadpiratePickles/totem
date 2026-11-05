#pragma once

// FallGait: fall detection and step cadence from accelerometer magnitude.
// Only SensorChannel::AccelMagMilliG samples are used; all timing comes from the sample's
// t_ms (injected clock, no wall clock).
//
// Fall rule (v2, with post-impact confirmation): a sample < kFreeFallMilliG records a free-fall
// time; a later sample > kImpactMilliG within kImpactWindowMs opens a fall CANDIDATE (it does NOT
// latch immediately). The candidate is CONFIRMED -- fallDetected() -> true -- only after the wearer
// stays inactive (|a - kRestMilliG| <= kActivityDeltaMilliG) for kConfirmMs past the impact. Any
// post-impact motion beyond that band cancels the candidate (they got up / it was a false hit), so a
// lone slap-then-move no longer trips a fall. A lone dip, a lone impact, or an impact before the dip
// is still not even a candidate. The latch stays until clearFall().
//
// Gait rule: a step is a below->above CROSSING of kStepThresholdMilliG (a sample
// > threshold while the previous accel sample was <= threshold). A sustained plateau
// above the threshold is therefore ONE step, not one per sample.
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
    bool above_ = false;  // previous accel sample was above the step threshold
    uint32_t steps_ = 0;
    uint64_t lastT_ = 0;
    std::array<uint64_t, kRing> stepT_{};  // recent step timestamps (ring)
    std::size_t head_ = 0;                 // next write index
    std::size_t count_ = 0;                // valid entries (<= kRing)
};

}  // namespace totem::wellness
