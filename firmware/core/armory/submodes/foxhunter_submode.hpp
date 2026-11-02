#pragma once

#include <optional>

#include "core/armory/closeness.hpp"
#include "core/armory/submode.hpp"

namespace totem::armory {

// OUI-Spy "Foxhunter": lock one BLE target and report its signal strength. Emits ONLY
// Proximity (never Detection); the service turns closeness into the Geiger haptic cadence.
// RSSI -> closeness uses the shared rssiToCloseness() (closeness.hpp).
class FoxhunterSubmode : public IDetectorSubmode {
public:
    Submode id() const override { return Submode::Foxhunter; }
    uint8_t bands() const override { return static_cast<uint8_t>(Band::Ble); }
    void onObservation(const Observation& obs, DetectSink& sink) override;
    void tick(uint64_t, DetectSink&) override {}

    void lock(const Mac& target) { target_ = target; }
    void unlock() { target_.reset(); }
    bool locked() const { return target_.has_value(); }

private:
    std::optional<Mac> target_;
};

}  // namespace totem::armory
