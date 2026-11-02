#pragma once

// FallGait: fall detection and step cadence from accelerometer magnitude.
// Only SensorChannel::AccelMagMilliG samples are used; all timing comes from the sample's
// t_ms (injected clock, no wall clock).
//
// Fall rule: a sample < kFreeFallMilliG records a free-fall time. A later sample
// > kImpactMilliG with (t - freeFallTime) <= kImpactWindowMs latches fallDetected().
// A lone dip, a lone impact, an impact before the dip, or an impact after the window
// (the free-fall record expires) is NOT a fall. The latch stays until clearFall().
//
// Gait rule: a step is a below->above CROSSING of kStepThresholdMilliG (a sample
// > threshold while the previous accel sample was <= threshold). A sustained plateau
// above the threshold is therefore ONE step, not one per sample.
// cadence() = steps whose timestamp lies within the last kCadenceWindowMs of the most
// recent accel sample, scaled to steps/min.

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

    void onSample(const SensorSample& s);
    bool fallDetected() const { return fall_; }
    void clearFall() { fall_ = false; }
    int cadence() const;  // steps per minute over the recent window
    uint32_t steps() const { return steps_; }

private:
    static constexpr std::size_t kRing = 64;

    bool fall_ = false;
    bool haveDip_ = false;
    uint64_t dipT_ = 0;
    bool above_ = false;  // previous accel sample was above the step threshold
    uint32_t steps_ = 0;
    uint64_t lastT_ = 0;
    std::array<uint64_t, kRing> stepT_{};  // recent step timestamps (ring)
    std::size_t head_ = 0;                 // next write index
    std::size_t count_ = 0;                // valid entries (<= kRing)
};

}  // namespace totem::wellness
