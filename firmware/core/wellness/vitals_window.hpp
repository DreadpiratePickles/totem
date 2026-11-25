#pragma once

// Rolling vitals + heart-rate variability (HRV) over time-keyed windows.
//
// Windows are keyed by SensorSample::t_ms. "Now" is the newest t_ms ever seen on any
// channel; on every onSample() anything older than (now - span) is dropped. A sample whose
// age equals the span exactly is kept.
//
//   HR / SpO2 / Respiration mean : last kVitalsSpanMs  = 60000 ms  (1 min)
//   RR intervals (RMSSD / SDNN)  : last kRrSpanMs      = 300000 ms (5 min)
//
// HRV statistics are gated: rmssd()/sdnn() return nullopt until the RR window holds at
// least kMinRr = 5 intervals. Means return nullopt on an empty window. All statistics are
// computed in double and rounded to int at the boundary.
//
// RMSSD differences only genuinely consecutive beats: a successive RR pair whose arrival-time
// gap exceeds kRrGapFactor x the interval spans a dropped beat (motion / lost contact), so
// differencing across it would corrupt the value; such a pair is skipped. rmssd() returns
// nullopt if the gate is open but no consecutive-beat pair survives.
//
// Artefact handling (W-3): before RMSSD / SDNN, each run of consecutive beats (split at dropout gaps
// and out-of-order samples) of at least rr::kMinIntervals intervals is classified with the Lipponen &
// Tarvainen 2019 algorithm (see rr_artifacts.hpp: ectopic, long/short, missed and extra beats) and
// corrected deterministically (extra beats merged, missed beats split, ectopic / long-short intervals
// replaced by the local mean; total time is conserved). RMSSD differences and SDNN are then taken over
// the corrected series. rrArtifacts() reports how many beats of each class were found. Runs shorter than
// kMinIntervals are used as they are.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

#include "core/wellness/rr_artifacts.hpp"
#include "core/wellness/sample.hpp"

namespace totem::wellness {

class VitalsWindow {
public:
    static constexpr uint64_t kVitalsSpanMs = 60000;
    static constexpr uint64_t kRrSpanMs = 300000;
    static constexpr std::size_t kMinRr = 5;
    // A successive RR pair counts as consecutive beats only while its arrival-time gap stays
    // within this multiple of the interval; beyond it a beat was dropped (see rmssd()).
    static constexpr double kRrGapFactor = 1.5;

    void onSample(const SensorSample&);

    std::optional<int> hr() const;           // mean HeartRate over the 60 s window
    std::optional<int> spo2() const;         // mean Spo2 over the 60 s window
    std::optional<int> respiration() const;  // mean Respiration over the 60 s window
    std::optional<int> rmssd() const;        // sqrt(mean of successive RR diffs squared), ms
    std::optional<int> sdnn() const;         // population stddev of RR, ms
    // Artefact beats found (and corrected) in the current RR window, summed over consecutive-beat runs.
    rr::ArtifactCounts rrArtifacts() const;

private:
    struct Point {
        uint64_t t_ms;
        int32_t value;
    };

    void evict();
    // Corrected consecutive-beat runs of the RR window (artefacts classified per run).
    std::vector<std::vector<double>> correctedRuns(rr::ArtifactCounts* counts) const;

    std::deque<Point> hr_;
    std::deque<Point> spo2_;
    std::deque<Point> resp_;
    std::deque<Point> rr_;  // arrival order (successive differences depend on it)
    uint64_t now_ms_ = 0;
};

}  // namespace totem::wellness
