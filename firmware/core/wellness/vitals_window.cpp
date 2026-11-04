#include "core/wellness/vitals_window.hpp"

#include <algorithm>
#include <cmath>

namespace totem::wellness {

namespace {

template <typename Deque>
void dropOlderThan(Deque& d, uint64_t cutoff) {
    std::erase_if(d, [cutoff](const auto& p) { return p.t_ms < cutoff; });
}

// Mean of the values, rounded; nullopt when empty (no division by zero).
template <typename Deque>
std::optional<int> meanOf(const Deque& d) {
    if (d.empty()) return std::nullopt;
    double sum = 0.0;
    for (const auto& p : d) sum += static_cast<double>(p.value);
    return static_cast<int>(std::llround(sum / static_cast<double>(d.size())));
}

}  // namespace

void VitalsWindow::onSample(const SensorSample& s) {
    std::deque<Point>* target = nullptr;
    switch (s.channel) {
        case SensorChannel::HeartRate: target = &hr_; break;
        case SensorChannel::Spo2: target = &spo2_; break;
        case SensorChannel::Respiration: target = &resp_; break;
        case SensorChannel::RrInterval: target = &rr_; break;
        default: break;  // other channels are not tracked here
    }
    // "Now" only moves forward, so an out-of-order sample cannot underflow the cutoff.
    now_ms_ = std::max(now_ms_, s.t_ms);
    if (target) target->push_back(Point{s.t_ms, s.value});
    evict();
}

void VitalsWindow::evict() {
    const uint64_t vitalsCutoff = now_ms_ > kVitalsSpanMs ? now_ms_ - kVitalsSpanMs : 0;
    const uint64_t rrCutoff = now_ms_ > kRrSpanMs ? now_ms_ - kRrSpanMs : 0;
    dropOlderThan(hr_, vitalsCutoff);
    dropOlderThan(spo2_, vitalsCutoff);
    dropOlderThan(resp_, vitalsCutoff);
    dropOlderThan(rr_, rrCutoff);
}

std::optional<int> VitalsWindow::hr() const { return meanOf(hr_); }
std::optional<int> VitalsWindow::spo2() const { return meanOf(spo2_); }
std::optional<int> VitalsWindow::respiration() const { return meanOf(resp_); }

std::optional<int> VitalsWindow::rmssd() const {
    if (rr_.size() < kMinRr) return std::nullopt;
    double sumSq = 0.0;
    std::size_t pairs = 0;
    for (std::size_t i = 1; i < rr_.size(); ++i) {
        // Difference genuinely consecutive beats only. If the arrival-time gap between two RR
        // samples is far larger than one interval, a beat was dropped (motion, lost contact):
        // the pair is not beat-to-beat variability, and differencing across it inflates RMSSD.
        if (rr_[i].t_ms < rr_[i - 1].t_ms) continue;  // out of order: not consecutive
        const double dt = static_cast<double>(rr_[i].t_ms - rr_[i - 1].t_ms);
        if (dt > kRrGapFactor * static_cast<double>(rr_[i].value)) continue;
        const double d = static_cast<double>(rr_[i].value) - static_cast<double>(rr_[i - 1].value);
        sumSq += d * d;
        ++pairs;
    }
    if (pairs == 0) return std::nullopt;  // gate open but every pair spans a dropout
    return static_cast<int>(std::llround(std::sqrt(sumSq / static_cast<double>(pairs))));
}

std::optional<int> VitalsWindow::sdnn() const {
    if (rr_.size() < kMinRr) return std::nullopt;
    const double n = static_cast<double>(rr_.size());
    double sum = 0.0;
    for (const auto& p : rr_) sum += static_cast<double>(p.value);
    const double mean = sum / n;
    double sq = 0.0;
    for (const auto& p : rr_) {
        const double d = static_cast<double>(p.value) - mean;
        sq += d * d;
    }
    return static_cast<int>(std::llround(std::sqrt(sq / n)));
}

}  // namespace totem::wellness
