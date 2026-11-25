#pragma once

// StaleRun: the bounded rule that lets a "newest timestamp" clock recover from a bad future timestamp.
//
// A clock that is the maximum of all timestamps seen never goes back, so one bad future timestamp would
// otherwise make every later sample look ancient forever. observe() is called for every sample with the
// clock as it stands; it returns true when `runLength` samples in a row were each more than `toleranceMs`
// behind the clock and within `toleranceMs` of the sample before. The caller then sets its clock to
// newest(). Any sample that is not stale ends the run, so isolated or scattered late samples never
// trigger it. No subtraction here can wrap.

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace totem::wellness {

class StaleRun {
public:
    StaleRun(uint64_t toleranceMs, std::size_t runLength) : tol_(toleranceMs), need_(runLength) {}

    bool observe(uint64_t t, uint64_t clock) {
        if (t >= clock || clock - t <= tol_) {
            n_ = 0;
            return false;
        }
        const uint64_t step = t >= last_ ? t - last_ : last_ - t;
        if (n_ == 0 || step > tol_) {  // a new run
            n_ = 0;
            newest_ = t;
        }
        last_ = t;
        newest_ = std::max(newest_, t);
        if (++n_ < need_) return false;
        n_ = 0;
        return true;
    }
    uint64_t newest() const { return newest_; }  // newest timestamp of the run observe() just completed

private:
    uint64_t tol_;
    std::size_t need_;
    std::size_t n_ = 0;
    uint64_t last_ = 0;
    uint64_t newest_ = 0;
};

}  // namespace totem::wellness
