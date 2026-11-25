#include "core/armory/co_travel.hpp"

#include <algorithm>
#include <tuple>

namespace totem::armory {

void CoTravel::setMode_(Mode m) {
    // Stillness always ends a bout. Otherwise only foot <-> vehicle does.
    if (m == Mode::Still || (m != mode_ && (m == Mode::Vehicle || mode_ == Mode::Vehicle))) ++bout_;
    mode_ = m;
}

void CoTravel::onMotion(const hal::MotionEvent& e) {
    switch (e.kind) {
        case hal::MotionKind::ActivityStill: setMode_(Mode::Still); break;
        case hal::MotionKind::ActivityWalk:
        case hal::MotionKind::ActivityRun: setMode_(Mode::OnFoot); break;
        case hal::MotionKind::ActivityVehicle: setMode_(Mode::Vehicle); break;
        case hal::MotionKind::Pdr:
            if (mode_ != Mode::Vehicle) odometerCm_ += e.count;
            break;
        default: break;
    }
}

CoTravel::Record* CoTravel::find_(const Mac& addr) {
    for (size_t i = 0; i < count_; ++i)
        if (records_[i].addr == addr) return &records_[i];
    return nullptr;
}

bool CoTravel::weaker_(const Record& a, const Record& b) {
    const auto rank = [](const Record& r) {
        return std::make_tuple(r.escalated, r.walkedCm > 0 || r.rideMs > 0, std::min(r.sightings, kMinSightings),
                               r.last);
    };
    return rank(a) < rank(b);
}

CoTravel::Record& CoTravel::slotFor_() {
    if (count_ < kMaxTracked) return records_[count_++];
    return *std::min_element(records_.begin(), records_.end(), weaker_);
}

void CoTravel::restart_(Record& r, const Mac& addr, uint64_t t_ms) const {
    r = Record{};
    r.addr = addr;
    r.bout = bout_;
    r.first = r.last = t_ms;
    r.runStartCm = r.lastCm = odometerCm_;
}

bool CoTravel::onSighting(const Mac& addr, uint64_t t_ms) {
    Record* r = find_(addr);
    if (!r) {
        r = &slotFor_();
        restart_(*r, addr, t_ms);
    } else if (t_ms > r->first && t_ms - r->first > kWindowMs) {
        restart_(*r, addr, t_ms);
    }

    const uint64_t dt = t_ms > r->last ? t_ms - r->last : 0;
    const bool sameBout = r->bout == bout_;
    if (sameBout && odometerCm_ - r->lastCm <= kMaxGapCm) {
        const uint64_t run = odometerCm_ - r->runStartCm;
        if (run >= kRelocationCm) {
            r->walkedCm += run - r->runCreditedCm;
            r->runCreditedCm = run;
        }
    } else {
        r->runStartCm = odometerCm_;
        r->runCreditedCm = 0;
    }
    if (sameBout && mode_ == Mode::Vehicle && dt <= kMaxGapMs) r->rideMs += dt;

    r->bout = bout_;
    r->lastCm = odometerCm_;
    r->last = std::max(r->last, t_ms);
    if (r->sightings < kMinSightings) ++r->sightings;

    const bool longEnough = r->last - r->first >= kMinSpanMs && r->sightings >= kMinSightings;
    const bool movedTogether = r->walkedCm >= kMinDistanceCm || r->rideMs >= kMinRideMs;
    if (longEnough && movedTogether) r->escalated = true;
    return r->escalated;
}

bool CoTravel::escalated(const Mac& addr) const {
    for (size_t i = 0; i < count_; ++i)
        if (records_[i].addr == addr) return records_[i].escalated;
    return false;
}

void CoTravel::expire(uint64_t now_ms) {
    for (size_t i = 0; i < count_;) {
        if (now_ms > records_[i].last && now_ms - records_[i].last > kWindowMs)
            records_[i] = records_[--count_];
        else
            ++i;
    }
}

}  // namespace totem::armory
