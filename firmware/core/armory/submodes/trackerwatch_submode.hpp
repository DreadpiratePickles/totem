#pragma once

#include <cstdint>

#include "core/armory/co_travel.hpp"
#include "core/armory/detection_table.hpp"
#include "core/armory/submode.hpp"

namespace totem::armory {

// TrackerWatch: unwanted-tracker (AirTag-style) detection. Emits a Category::Tracker Detection for a
// SEPARATED tracker (away from its owner -- the one that may be following you); near-owner trackers
// (someone's own device nearby) are ignored. Uses a 24-HOUR row TTL, not the 5-minute one the other
// submodes use: a separated tracker holds one BLE address for up to 24 h, and that persistence is
// the signal (firstSeen..lastSeen is how long it has been near you). Holds no external reference.
//
// Every separated sighting is reported. Detection::coTravel is the escalation: CoTravel sets it once the
// tracker was also heard while the wearer moved. Feed the motion hub's events to onMotion(); without
// them nothing is ever escalated.
class TrackerWatchSubmode : public IDetectorSubmode {
public:
    static constexpr uint64_t kTtlMs = 86400000;  // 24 hours

    TrackerWatchSubmode() : table_(Submode::TrackerWatch) {}

    Submode id() const override { return Submode::TrackerWatch; }
    uint8_t bands() const override { return static_cast<uint8_t>(Band::Ble); }
    void onObservation(const Observation& obs, DetectSink& sink) override;
    void onMotion(const hal::MotionEvent& e) { coTravel_.onMotion(e); }
    void tick(uint64_t now_ms, DetectSink&) override {
        table_.expire(now_ms, kTtlMs);
        coTravel_.expire(now_ms);
    }

private:
    DetectionTable table_;
    CoTravel coTravel_;
};

}  // namespace totem::armory
