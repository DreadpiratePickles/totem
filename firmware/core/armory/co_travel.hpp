#pragma once

// CoTravel: decides whether a separated tracker has been travelling with the wearer. A tracker is
// escalated only when, inside one 24-hour window, it was heard over enough TIME and while the wearer
// MOVED with it. Sitting next to a tag all day, or passing one on a walk, does not escalate.
//
// Movement comes from the motion hub events (core/hal/motion_hub.hpp). There is no position fix, so
// "moved with it" means the tag kept being heard while the wearer moved:
//   On foot : a run of sightings in one walking bout, each within kMaxGapCm of dead-reckoned distance
//             (MotionKind::Pdr) of the last. A run counts once it reaches kRelocationCm, and all runs in
//             the window must total kMinDistanceCm. ActivityStill, or a change between foot and vehicle,
//             ends the bout, so indoor pacing does not add up.
//   Vehicle : time between sightings at most kMaxGapMs apart inside one ActivityVehicle bout; the total
//             must reach kMinRideMs. (The hub gives no distance in a vehicle.)
// Step, SignificantMotion and the gesture events carry no distance and are ignored.
//
// Where the numbers come from:
//   kWindowMs                  DULT draft -01 section 3.5.1: a separated accessory keeps one address for
//                              24 h. A tracker is identified by address, so this is the longest window.
//   kMinSpanMs, kMinSightings, AirGuard (arXiv:2202.11813 section 4.1.2): received for longer than
//   kMinDistanceCm             30 min, found at least three times, travelled with the user 400 m.
//   kRelocationCm              AirGuard BackgroundBluetoothScanner.kt MAX_DISTANCE_UNTIL_NEW_LOCATION.
//   kMaxGapCm, kMaxGapMs,      Design choices, not from a source; they need field tuning. kMaxGapCm is half
//   kMinRideMs                 of kRelocationCm: a fixed tag heard within 37 m cannot bridge an out-and-back
//                              walk long enough to count.
//
// Known limits: more than kMaxTracked fresh addresses between two sightings of a tag evict it, so a strong
// local flood of valid separated-tracker adverts can still hide one; a tag that changes address faster than the criteria are met is never escalated; sharing a
// train with someone else's separated tag can escalate (AirGuard reports the same); walking 400 m in long
// uninterrupted bouts inside one tag's range can escalate.
//
// Memory: a fixed array of kMaxTracked records. When full, the weakest record is replaced: one that is not
// escalated, has no movement evidence, has the fewest sightings (counted up to kMinSightings), and was heard
// longest ago, in that order.

#include <array>
#include <cstddef>
#include <cstdint>

#include "core/armory/observation.hpp"
#include "core/hal/motion_hub.hpp"

namespace totem::armory {

class CoTravel {
public:
    static constexpr uint64_t kWindowMs = 24ull * 3600 * 1000;
    static constexpr uint64_t kMinSpanMs = 30ull * 60 * 1000;
    static constexpr uint32_t kMinSightings = 3;
    static constexpr uint64_t kMinDistanceCm = 40000;
    static constexpr uint64_t kRelocationCm = 15000;
    static constexpr uint64_t kMaxGapCm = kRelocationCm / 2;
    static constexpr uint64_t kMaxGapMs = 60000;
    static constexpr uint64_t kMinRideMs = 5ull * 60 * 1000;
    static constexpr size_t kMaxTracked = 512;

    void onMotion(const hal::MotionEvent& e);
    // A separated tracker was heard. Returns escalated(addr).
    bool onSighting(const Mac& addr, uint64_t t_ms);
    bool escalated(const Mac& addr) const;
    // Drop trackers not heard for more than kWindowMs.
    void expire(uint64_t now_ms);
    size_t size() const { return count_; }

private:
    enum class Mode : uint8_t { Still, OnFoot, Vehicle };

    struct Record {
        Mac addr{};
        bool escalated = false;
        uint32_t sightings = 0;
        uint32_t bout = 0;
        uint64_t first = 0, last = 0;
        uint64_t runStartCm = 0;     // odometer where the current run began
        uint64_t runCreditedCm = 0;  // part of the current run already in walkedCm
        uint64_t lastCm = 0;         // odometer at the last sighting
        uint64_t walkedCm = 0;
        uint64_t rideMs = 0;
    };

    void setMode_(Mode m);
    Record* find_(const Mac& addr);
    Record& slotFor_();
    void restart_(Record& r, const Mac& addr, uint64_t t_ms) const;
    static bool weaker_(const Record& a, const Record& b);

    std::array<Record, kMaxTracked> records_{};
    size_t count_ = 0;
    uint64_t odometerCm_ = 0;
    uint32_t bout_ = 0;
    Mode mode_ = Mode::Still;
};

}  // namespace totem::armory
