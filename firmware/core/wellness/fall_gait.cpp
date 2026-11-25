#include "core/wellness/fall_gait.hpp"

#include <algorithm>

namespace totem::wellness {

void FallGait::onSample(const SensorSample& s) {
    if (s.channel != SensorChannel::AccelMagMilliG) return;
    if (!haveT_) {
        process_(s);
        return;
    }
    if (s.t_ms >= lastT_ && s.t_ms - lastT_ <= kMaxForwardStepMs) {
        // Only a sample that ADVANCES the clock proves it is alive; a repeat of a bad time must not.
        if (s.t_ms > lastT_) heldCount_ = 0;
        process_(s);
        return;
    }
    // Older than the clock, or implausibly far ahead of it: hold it, and start over if it does not
    // continue the run held so far.
    if (heldCount_ > 0) {
        const uint64_t prev = held_[heldCount_ - 1].t_ms;
        if (s.t_ms < prev || s.t_ms - prev > kMaxForwardStepMs) heldCount_ = 0;
    }
    held_[heldCount_++] = s;
    if (heldCount_ == kResyncSamples) resync_();
}

void FallGait::resync_() {
    haveT_ = false;
    haveDip_ = false;
    candidate_ = false;
    haveStep_ = false;
    head_ = 0;
    count_ = 0;
    heldCount_ = 0;
    for (const SensorSample& s : held_) process_(s);  // non-decreasing by construction
}

void FallGait::process_(const SensorSample& s) {
    const bool first = !haveT_;
    const uint64_t prevT = first ? s.t_ms : lastT_;
    haveT_ = true;
    lastT_ = s.t_ms;

    // Post-impact confirmation of a pending candidate (see the fall rule in the header).
    if (candidate_) {
        const int64_t dev = static_cast<int64_t>(s.value) - kRestMilliG;
        const bool inactive = dev >= -kActivityDeltaMilliG && dev <= kActivityDeltaMilliG;
        if (s.t_ms - prevT > kMaxInactivityGapMs) {
            candidate_ = false;  // unobserved time: no conclusion
        } else if (s.t_ms - impactT_ < kSettleMs && settleSamples_ < kMaxSettleSamples) {
            ++settleSamples_;
            impactMag_ = std::max(impactMag_, s.value);
        } else if (!inactive) {
            candidate_ = false;  // motion after impact -> not an incapacitating fall
        } else {
            if (s.t_ms > prevT) ++inactiveSamples_;
            if (s.t_ms - impactT_ >= kConfirmMs && inactiveSamples_ >= kMinInactivitySamples) {
                fall_ = true;
                candidate_ = false;  // confirmed
            }
        }
    }

    // Dip then impact opens a CANDIDATE (it does NOT latch a fall immediately).
    if (haveDip_ && s.t_ms - dipT_ > kImpactWindowMs) haveDip_ = false;
    if (s.value < kFreeFallMilliG) {
        haveDip_ = true;
        dipT_ = s.t_ms;
    } else if ((s.value > kImpactMilliG && haveDip_) || s.value > kStrongImpactMilliG) {
        // No free-fall dip seen (sparse/low-rate sampling can miss it): a very large impact alone opens a
        // candidate too. An impact inside the settle of an earlier one is the same event: keep its peak.
        impactMag_ = candidate_ ? std::max(impactMag_, s.value) : s.value;
        candidate_ = true;
        impactT_ = s.t_ms;
        settleSamples_ = 0;
        inactiveSamples_ = 0;
        haveDip_ = false;  // consumed; a new dip is needed for another dip candidate
    }

    // Gait: a step is a crossing above kStepThresholdMilliG with hysteresis (the signal must first
    // drop below kStepReleaseMilliG to re-arm) and a refractory kMinStepIntervalMs between steps.
    if (s.value > kStepThresholdMilliG) {
        const bool crossing = !above_ && !first;  // the first sample on a clock has no predecessor
        above_ = true;
        if (crossing && (!haveStep_ || s.t_ms - lastStepT_ >= kMinStepIntervalMs)) {
            ++steps_;
            haveStep_ = true;
            lastStepT_ = s.t_ms;
            stepT_[head_] = s.t_ms;
            head_ = (head_ + 1) % kRing;
            if (count_ < kRing) ++count_;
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
