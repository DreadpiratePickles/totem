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
    trackClock(s.t_ms);
    if (target) {
        target->push_back(Point{s.t_ms, s.value});
        if (target->size() > kMaxPoints) target->pop_front();
    }
    evict();
}

// "Now" is the newest timestamp, so an out-of-order sample cannot underflow the cutoff; a run of stale
// samples moves it back (see the header).
void VitalsWindow::trackClock(uint64_t t_ms) {
    if (!stale_.observe(t_ms, now_ms_)) {
        now_ms_ = std::max(now_ms_, t_ms);
        return;
    }
    now_ms_ = stale_.newest();
    for (std::deque<Point>* d : {&hr_, &spo2_, &resp_, &rr_})
        std::erase_if(*d, [this](const Point& p) { return p.t_ms > now_ms_; });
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

std::vector<std::vector<double>> VitalsWindow::correctedRuns(rr::ArtifactCounts* counts) const {
    if (counts) *counts = rr::ArtifactCounts{};
    std::vector<std::vector<double>> runs;
    std::vector<double> cur;
    auto flush = [&]() {
        if (cur.empty()) return;
        rr::ArtifactCounts c;
        runs.push_back(rr::correctIntervals(cur, &c));  // shorter than kMinIntervals: unchanged
        if (counts) {
            counts->ectopic += c.ectopic;
            counts->missed += c.missed;
            counts->extra += c.extra;
            counts->longshort += c.longshort;
        }
        cur.clear();
    };
    for (std::size_t i = 0; i < rr_.size(); ++i) {
        // A run breaks where the pair is not genuinely consecutive: out of order, or the arrival gap
        // is far larger than one interval (a beat was dropped: motion, lost contact).
        if (i > 0) {
            const bool outOfOrder = rr_[i].t_ms < rr_[i - 1].t_ms;
            const bool gap = !outOfOrder && static_cast<double>(rr_[i].t_ms - rr_[i - 1].t_ms) >
                                                kRrGapFactor * static_cast<double>(rr_[i].value);
            if (outOfOrder || gap) flush();
        }
        cur.push_back(static_cast<double>(rr_[i].value));
    }
    flush();
    return runs;
}

rr::ArtifactCounts VitalsWindow::rrArtifacts() const {
    rr::ArtifactCounts c;
    (void)correctedRuns(&c);
    return c;
}

std::optional<int> VitalsWindow::rmssd() const {
    if (rr_.size() < kMinRr) return std::nullopt;
    double sumSq = 0.0;
    std::size_t pairs = 0;
    for (const auto& run : correctedRuns(nullptr)) {
        for (std::size_t i = 1; i < run.size(); ++i) {
            const double d = run[i] - run[i - 1];
            sumSq += d * d;
            ++pairs;
        }
    }
    if (pairs == 0) return std::nullopt;  // gate open but every pair spans a dropout
    return static_cast<int>(std::llround(std::sqrt(sumSq / static_cast<double>(pairs))));
}

std::optional<int> VitalsWindow::sdnn() const {
    if (rr_.size() < kMinRr) return std::nullopt;
    std::vector<double> all;
    for (const auto& run : correctedRuns(nullptr)) all.insert(all.end(), run.begin(), run.end());
    if (all.empty()) return std::nullopt;
    const double n = static_cast<double>(all.size());
    double sum = 0.0;
    for (double v : all) sum += v;
    const double mean = sum / n;
    double sq = 0.0;
    for (double v : all) sq += (v - mean) * (v - mean);
    return static_cast<int>(std::llround(std::sqrt(sq / n)));
}

}  // namespace totem::wellness
