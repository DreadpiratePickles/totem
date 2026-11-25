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
//   kAlpha   = 0.05  EWMA smoothing factor (~20 resting updates per time constant). The service
//                    updates once per tick (~1 Hz), so this baseline follows the last minute or so: it
//                    shows a CHANGE, and absorbs any lasting shift. Comparing against earlier nights is
//                    NightlyBaseline's job (below).
//   kWarmup  = 20    resting updates required before ready() becomes true.
//   kNotReady = -1   sentinel returned by every getter while !ready(), and by a getter for a
//                    channel that has never been seeded (e.g. a sensor that is always absent),
//                    even when ready(). Callers must gate on ready() and check for kNotReady.
//
// The EWMA is kept in double internally; getters round to the nearest int (std::lround).

#include <array>
#include <cstdint>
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

// ---------------------------------------------------------------------------------------------
// Nightly baseline (W-4). A wellness indicator, not a diagnosis: it only measures how far a night's
// resting values sit from the wearer's own recent nights.
//
//   NightlyAggregator : turns the stream of resting updates into ONE summary per night (per-channel
//                       mean of the resting samples). The caller supplies the night id (e.g. a day
//                       bucket of the injected clock); a summary is emitted when the id moves on.
//                       Nights with fewer than kMinNightSamples resting samples are discarded
//                       (too little data to represent a night). An older id is ignored (out of order),
//                       unless rewind() told it that the clock was corrected.
//   NightlyBaseline   : per-channel EWMA mean and variance OVER NIGHTS (kNightAlpha). Nights are counted
//                       PER CHANNEL: a channel is ready after kMinNights nights in which it was present,
//                       so a night without a channel never counts towards it. adverseZ() gives the personal z-score of a night
//                       against it in the adverse direction (HR/temp/resp up, HRV down), with the SD
//                       floored at the same physiological floors the IllnessRadar uses.
// The freeze policy (do not learn from nights while illness is flagged) lives in IllnessTrend.
// ---------------------------------------------------------------------------------------------
enum class NightChannel : uint8_t { Hr = 0, Hrv, SkinTemp, Resp };
constexpr std::size_t kNightChannels = 4;

struct NightSummary {
    uint32_t nightId = 0;
    int samples = 0;  // resting samples that contributed
    int hr = PersonalBaseline::kNotReady;
    int hrv = PersonalBaseline::kNotReady;
    int skinTempC = PersonalBaseline::kNotReady;  // centi-degC
    int respiration = PersonalBaseline::kNotReady;
};

class NightlyAggregator {
public:
    static constexpr int kMinNightSamples = 10;

    // Feed one aggregation step. Returns the summary of the PREVIOUS night when nightId moves forward
    // (and it had enough samples). Non-resting steps never contribute (but still advance the night).
    std::optional<NightSummary> add(uint32_t nightId, bool resting, std::optional<int> hr,
                                    std::optional<int> hrv, std::optional<int> skinTempC,
                                    std::optional<int> respiration);
    // The clock was corrected backwards to nightId: an open night with a LATER id belonged to the
    // abandoned clock and is dropped (never emitted), so the corrected stream is not ignored as out of
    // order. No effect when the open night is not later.
    void rewind(uint32_t nightId);
    void reset();

private:
    struct Acc {
        double sum = 0.0;
        int n = 0;
        void add(std::optional<int> v) {
            if (v) {
                sum += static_cast<double>(*v);
                ++n;
            }
        }
        int mean() const;
    };
    std::optional<NightSummary> close();

    bool open_ = false;
    uint32_t id_ = 0;
    int samples_ = 0;
    Acc hr_, hrv_, temp_, resp_;
};

class NightlyBaseline {
public:
    static constexpr int kMinNights = 5;
    static constexpr double kNightAlpha = 0.15;  // engineering choice: ~6-night time constant
    // SD floors (same values as IllnessRadar's kFloor*): HR bpm, HRV ms, skin centi-degC, resp brpm.
    static constexpr double kFloorHr = 10.0 / 3.0;
    static constexpr double kFloorHrv = 16.0 / 3.0;
    static constexpr double kFloorTemp = 60.0 / 3.0;
    static constexpr double kFloorResp = 6.0 / 3.0;

    bool ready(NightChannel c) const { return nights(c) >= kMinNights; }
    bool ready() const;                  // at least one channel is ready
    int nights() const { return nights_; }  // nights learned with at least one channel present
    int nights(NightChannel c) const { return ch_[static_cast<std::size_t>(c)].nights; }
    double mean(NightChannel c) const;  // -1.0 if the channel was never seeded
    double sd(NightChannel c) const;    // effective (floored) SD

    // Adverse z-score of a night against the CURRENT baseline per channel; 0 for a channel
    // that is not ready or is absent. Does not modify the baseline.
    std::array<double, kNightChannels> adverseZ(const NightSummary& n) const;

    // Learn from a night. Counts as one night for each channel it has.
    void update(const NightSummary& n);
    void reset();

private:
    struct Ch {
        double value = 0.0;
        double variance = 0.0;
        int nights = 0;
        void feed(int v);
    };
    static double floorOf(NightChannel c);
    std::array<Ch, kNightChannels> ch_{};
    int nights_ = 0;
};

}  // namespace totem::wellness
