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

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>

#include "core/wellness/sample.hpp"

namespace totem::wellness {

class VitalsWindow {
public:
    static constexpr uint64_t kVitalsSpanMs = 60000;
    static constexpr uint64_t kRrSpanMs = 300000;
    static constexpr std::size_t kMinRr = 5;

    void onSample(const SensorSample&);

    std::optional<int> hr() const;           // mean HeartRate over the 60 s window
    std::optional<int> spo2() const;         // mean Spo2 over the 60 s window
    std::optional<int> respiration() const;  // mean Respiration over the 60 s window
    std::optional<int> rmssd() const;        // sqrt(mean of successive RR diffs squared), ms
    std::optional<int> sdnn() const;         // population stddev of RR, ms

private:
    struct Point {
        uint64_t t_ms;
        int32_t value;
    };

    void evict();

    std::deque<Point> hr_;
    std::deque<Point> spo2_;
    std::deque<Point> resp_;
    std::deque<Point> rr_;  // arrival order (successive differences depend on it)
    uint64_t now_ms_ = 0;
};

}  // namespace totem::wellness
