#pragma once

// FallGait: fall detection and step cadence from accelerometer magnitude.
// Only SensorChannel::AccelMagMilliG samples are used; all timing comes from the sample's
// t_ms (injected clock, no wall clock).
//
// Timestamps. The detector keeps the newest accepted accel time (the clock). A sample is accepted when
// it is not older than the clock and not more than kMaxForwardStepMs ahead of it. Anything else (older,
// or implausibly far in the future) is HELD, not used. Held samples are discarded as soon as an accepted
// sample advances the clock, so isolated late samples and single bad timestamps change nothing. When
// kResyncSamples held samples in a row agree with each other (non-decreasing, steps within
// kMaxForwardStepMs) while nothing advances the clock, the clock itself was wrong or the stream really
// paused: the detector drops the state that is expressed in the abandoned time (dip, candidate, step
// window; the step total and a latched fall are kept) and replays the held samples on the new clock.
// Recovery therefore takes at most kResyncSamples samples and loses none of them. Accepted time never
// moves backwards between resyncs, so no unsigned subtraction here can wrap.
//
// Fall rule: a sample < kFreeFallMilliG records a free-fall time; a later sample > kImpactMilliG within
// kImpactWindowMs opens a fall CANDIDATE (it does NOT latch immediately). A very large impact
// (> kStrongImpactMilliG) opens one even with no preceding dip (low-rate sampling can miss the dip).
//   Settle:     for kSettleMs after the impact the pulse's own tail, the bounce and the ringing are
//               expected, so nothing is judged. A further strong impact restarts the settle; the largest
//               magnitude seen is the reported impact. The settle is also bounded to kMaxSettleSamples
//               samples, so a frozen clock cannot hide motion in it.
//   Inactivity: after the settle every sample must satisfy |a - kRestMilliG| <= kActivityDeltaMilliG.
//               One that does not cancels the candidate (they got up / it was a false hit), also when it
//               repeats an earlier timestamp.
//   Evidence:   from the impact on, consecutive samples may be at most kMaxInactivityGapMs apart, else
//               the candidate is cancelled (nothing was observed, so nothing is concluded). At least
//               kMinInactivitySamples inactive samples at distinct timestamps are needed.
//   Confirm:    fallDetected() once an inactive sample arrives >= kConfirmMs after the impact with that
//               evidence. The latch stays until clearFall().
// A lone dip, a lone ordinary impact (kImpactMilliG..kStrongImpactMilliG), or an impact before the dip is
// not even a candidate. kSettleMs, kMaxSettleSamples, kMaxInactivityGapMs, kMinInactivitySamples,
// kMaxForwardStepMs and kResyncSamples are engineering choices, not values from a published study.
//
// Gait rule: a step is a below->above CROSSING of kStepThresholdMilliG with hysteresis: after a step
// the signal must drop below kStepReleaseMilliG before another crossing counts, and crossings closer
// than kMinStepIntervalMs to the previous step are ignored. A plateau or threshold jitter is ONE step. The first sample on a clock has no predecessor,
// so it is never a crossing.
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

    static constexpr uint64_t kSettleMs = 500;             // after an impact: not judged (pulse tail, bounce, ringing)
    static constexpr int kMaxSettleSamples = 200;          // the settle's sample bound (kSettleMs at 400 Hz)
    static constexpr uint64_t kMaxInactivityGapMs = 1500;  // larger hole in the data cancels (1 Hz data plus jitter passes)
    static constexpr int kMinInactivitySamples = 5;        // distinct-time inactive samples needed (kConfirmMs at 1 Hz)
    static constexpr uint64_t kMaxForwardStepMs = 120000;  // a larger forward jump is held until corroborated
    static constexpr std::size_t kResyncSamples = 8;       // agreeing held samples that replace the clock

    void onSample(const SensorSample& s);
    bool fallDetected() const { return fall_; }
    void clearFall() { fall_ = false; }
    int cadence() const;  // steps per minute over the recent window
    uint32_t steps() const { return steps_; }
    // Peak impact magnitude (milli-g) of the most recent fall candidate (what onFall should report).
    int32_t lastImpactMilliG() const { return impactMag_; }

private:
    static constexpr std::size_t kRing = 64;

    void process_(const SensorSample& s);  // an accepted sample (never older than lastT_)
    void resync_();                        // adopt the held run as the clock and replay it

    bool fall_ = false;
    bool haveDip_ = false;
    uint64_t dipT_ = 0;
    bool candidate_ = false;  // impact seen, awaiting post-impact confirmation
    uint64_t impactT_ = 0;
    int32_t impactMag_ = 0;    // peak |a| of the candidate's impact
    int settleSamples_ = 0;    // samples forgiven in the current settle
    int inactiveSamples_ = 0;  // inactive samples at distinct timestamps since the settle
    bool above_ = false;  // armed-off: above the step threshold and not yet released below kStepReleaseMilliG
    bool haveStep_ = false;
    uint64_t lastStepT_ = 0;
    bool haveT_ = false;  // lastT_ valid
    uint32_t steps_ = 0;
    uint64_t lastT_ = 0;
    std::array<uint64_t, kRing> stepT_{};  // recent step timestamps (ring)
    std::size_t head_ = 0;                 // next write index
    std::size_t count_ = 0;                // valid entries (<= kRing)
    std::array<SensorSample, kResyncSamples> held_{};  // the run of samples held back (see Timestamps)
    std::size_t heldCount_ = 0;
};

}  // namespace totem::wellness
