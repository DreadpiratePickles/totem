#include "core/wellness/fall_gait.hpp"

namespace totem::wellness {

void FallGait::onSample(const SensorSample& s) {
    if (s.channel != SensorChannel::AccelMagMilliG) return;
    lastT_ = s.t_ms;

    // Fall: dip then impact within the window.
    if (s.value < kFreeFallMilliG) {
        haveDip_ = true;
        dipT_ = s.t_ms;
    } else if (s.value > kImpactMilliG && haveDip_) {
        if (s.t_ms >= dipT_ && s.t_ms - dipT_ <= kImpactWindowMs) fall_ = true;
        haveDip_ = false;  // consumed (or expired); a new dip is needed for another fall
    }
    if (haveDip_ && s.t_ms > dipT_ && s.t_ms - dipT_ > kImpactWindowMs) haveDip_ = false;

    // Gait: count below->above crossings only.
    const bool above = s.value > kStepThresholdMilliG;
    if (above && !above_) {
        ++steps_;
        stepT_[head_] = s.t_ms;
        head_ = (head_ + 1) % kRing;
        if (count_ < kRing) ++count_;
    }
    above_ = above;
}

int FallGait::cadence() const {
    uint32_t n = 0;
    for (std::size_t i = 0; i < count_; ++i) {
        // Walk newest-first; stop at the first step older than the window.
        const uint64_t t = stepT_[(head_ + kRing - 1 - i) % kRing];
        if (lastT_ - t >= kCadenceWindowMs) break;
        ++n;
    }
    return static_cast<int>((static_cast<uint64_t>(n) * 60000u + kCadenceWindowMs / 2) /
                            kCadenceWindowMs);
}

}  // namespace totem::wellness
