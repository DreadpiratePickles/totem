#include "core/wellness/fall_gait.hpp"

namespace totem::wellness {

void FallGait::onSample(const SensorSample& s) {
    if (s.channel != SensorChannel::AccelMagMilliG) return;
    // Monotonic-safe: a sample older than the newest one seen is dropped, so lastT_ never moves
    // backwards and no `newer - older` unsigned subtraction below can wrap.
    if (haveT_ && s.t_ms < lastT_) return;
    haveT_ = true;
    lastT_ = s.t_ms;

    // Fall v2: post-impact confirmation. A pending candidate confirms after sustained inactivity,
    // or is cancelled by any post-impact motion. Only samples strictly after the impact count.
    if (candidate_ && s.t_ms > impactT_) {
        const int32_t dev = s.value - kRestMilliG;
        const bool inactive = dev >= -kActivityDeltaMilliG && dev <= kActivityDeltaMilliG;
        if (!inactive) {
            candidate_ = false;  // motion after impact -> not an incapacitating fall
        } else if (s.t_ms - impactT_ >= kConfirmMs) {
            fall_ = true;
            candidate_ = false;  // confirmed
        }
    }

    // Dip then impact opens a CANDIDATE (it does NOT latch a fall immediately).
    if (s.value < kFreeFallMilliG) {
        haveDip_ = true;
        dipT_ = s.t_ms;
    } else if (s.value > kImpactMilliG && haveDip_) {
        if (s.t_ms >= dipT_ && s.t_ms - dipT_ <= kImpactWindowMs) {
            candidate_ = true;
            impactT_ = s.t_ms;
            impactMag_ = s.value;
        }
        haveDip_ = false;  // consumed (or expired); a new dip is needed for another candidate
    } else if (s.value > kStrongImpactMilliG) {
        // No free-fall dip seen (sparse/low-rate sampling can miss it): a very large impact alone
        // opens a candidate, which still needs the same post-impact inactivity to confirm.
        candidate_ = true;
        impactT_ = s.t_ms;
        impactMag_ = s.value;
    }
    if (haveDip_ && s.t_ms > dipT_ && s.t_ms - dipT_ > kImpactWindowMs) haveDip_ = false;

    // Gait: a step is a crossing above kStepThresholdMilliG with hysteresis (the signal must first
    // drop below kStepReleaseMilliG to re-arm) and a refractory kMinStepIntervalMs between steps.
    if (s.value > kStepThresholdMilliG) {
        if (!above_) {
            above_ = true;
            if (!haveStep_ || s.t_ms - lastStepT_ >= kMinStepIntervalMs) {
                ++steps_;
                haveStep_ = true;
                lastStepT_ = s.t_ms;
                stepT_[head_] = s.t_ms;
                head_ = (head_ + 1) % kRing;
                if (count_ < kRing) ++count_;
            }
        }
    } else if (s.value < kStepReleaseMilliG) {
        above_ = false;
    }
}

int FallGait::cadence() const {
    uint32_t n = 0;
    for (std::size_t i = 0; i < count_; ++i) {
        // Walk newest-first; stop at the first step older than the window.
        const uint64_t t = stepT_[(head_ + kRing - 1 - i) % kRing];
        if (t > lastT_ || lastT_ - t >= kCadenceWindowMs) break;  // t <= lastT_ by construction
        ++n;
    }
    return static_cast<int>((static_cast<uint64_t>(n) * 60000u + kCadenceWindowMs / 2) /
                            kCadenceWindowMs);
}

}  // namespace totem::wellness
