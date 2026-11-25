#pragma once

#include <cstdint>

#include "core/armory/detection_table.hpp"
#include "core/armory/submode.hpp"

namespace totem::armory {

// Passive Remote ID detector (OUI-Spy "Sky Spy"). Open Drone ID rides inside BLE adverts (Service
// Data, UUID 0xFFFA) and Wi-Fi beacons (a vendor-specific element); see core/armory/odid.hpp.
// A payload that yields a Basic ID emits Detection{category=Drone, source=DroneWatch,
// label=<serial>}. If a Location message was also present the label becomes
// "<serial> @<lat_e7>,<lon_e7>" (raw degrees*1e7 integers, e.g. "SN1 @377749000,-1224194000").
// Location without a Basic ID emits nothing. One row per transmitter addr (BLE addr / Wi-Fi
// addr2); repeats bump hits via DetectionTable.
class DroneWatchSubmode : public IDetectorSubmode {
public:
    // Rows not seen for kTtlMs are dropped on tick() (5 minutes).
    static constexpr uint64_t kTtlMs = 300000;

    DroneWatchSubmode() : table_(Submode::DroneWatch) {}

    Submode id() const override { return Submode::DroneWatch; }
    uint8_t bands() const override {
        return static_cast<uint8_t>(Band::Ble) | static_cast<uint8_t>(Band::Wifi24);
    }
    void onObservation(const Observation& obs, DetectSink& sink) override;
    void tick(uint64_t now_ms, DetectSink&) override { table_.expire(now_ms, kTtlMs); }

private:
    DetectionTable table_;
};

}  // namespace totem::armory
