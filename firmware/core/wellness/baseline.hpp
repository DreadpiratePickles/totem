#pragma once

// Personal resting baselines (HR, HRV/RMSSD, skin temperature, respiration) as per-channel
// exponentially weighted moving averages (EWMA). Consumers (illness radar, readiness) compare
// live vitals against these.
//
// Inputs are plain ints / optionals; this header depends on no other wellness file.
//
// Update rule
//   * update() only touches state when resting == true. Non-resting calls are ignored entirely
//     (no EWMA movement, no warm-up advance).
//   * On a resting call, each channel that has a value is updated independently:
//       first value ever seen for the channel (since reset) seeds the EWMA directly;
//       afterwards  b = alpha * value + (1 - alpha) * b_prev   (computed in double).
//     Absent (nullopt) channels are left untouched.
//   * The warm-up counter advances by 1 on every resting call, regardless of which channels
//     were present.
//
// Constants
//   kAlpha   = 0.05  EWMA smoothing factor (slow: ~20 resting updates per time constant).
//   kWarmup  = 20    resting updates required before ready() becomes true.
//   kNotReady = -1   sentinel returned by every getter while !ready(), and by a getter for a
//                    channel that has never been seeded (e.g. a sensor that is always absent),
//                    even when ready(). Callers must gate on ready() and check for kNotReady.
//
// The EWMA is kept in double internally; getters round to the nearest int (std::lround).

#include <optional>

namespace totem::wellness {

class PersonalBaseline {
public:
    static constexpr double kAlpha = 0.05;
    static constexpr int kWarmup = 20;
    static constexpr int kNotReady = -1;
    static constexpr double kNotReadySd = -1.0;  // SD sentinel while !ready() or a channel is unseeded

    // Call once per aggregation step. Updates each channel's EWMA ONLY when resting==true and the
    // value is present. Advances the warm-up counter only on a resting update.
    void update(bool resting, std::optional<int> hr, std::optional<int> rmssd,
                std::optional<int> skinTempC, std::optional<int> respiration);

    bool ready() const;       // true after >= kWarmup resting updates
    int restingHr() const;    // baseline HR (bpm), kNotReady if !ready or never seeded
    int hrv() const;          // baseline RMSSD (ms)
    int skinTempC() const;    // baseline skin temp (centi-degC)
    int respiration() const;  // baseline respiration (breaths/min)

    // Per-channel EWMA standard deviation (same units as the matching mean getter), or kNotReadySd
    // while !ready() or the channel was never seeded. Enables personal-SD z-score anomaly detection
    // instead of fixed absolute thresholds.
    double restingHrSd() const;
    double hrvSd() const;
    double skinTempSd() const;
    double respirationSd() const;

    void reset();             // clears counter + values -> !ready

private:
    struct Channel {
        double value = 0.0;
        double variance = 0.0;  // EWMA variance (West's incremental update)
        bool seeded = false;
        void feed(std::optional<int> v);
    };
    int get(const Channel& c) const;
    double sdGet(const Channel& c) const;

    int restingUpdates_ = 0;
    Channel hr_, hrv_, temp_, resp_;
};

}  // namespace totem::wellness
