#pragma once
// Power & profile manager service (Phase 0: data model + prediction + event only).
//
// Holds the active power profile, exposes each profile's configuration, predicts
// remaining battery hours, and announces profile switches on the bus topic
// "power.profile" (payload: the profile name as a string).
//
// Deliberately NOT here yet (later phases): actual power gating, esp_pm locks, or
// sensor-rate enforcement. Nothing consumes profileConfig() to throttle hardware.

#include <cstdint>

#include "core/bus/bus.hpp"
#include "core/services/service.hpp"

namespace totem {

enum class Profile { Daily, Expedition, Sentinel, Sleep };

struct PowerProfile {
    uint8_t aodBrightness;   // always-on-display brightness, 0 = off
    uint16_t aodRefreshMs;   // AOD refresh period, 0 = display not refreshed
    uint16_t sensorHz;       // sensor sampling rate
    bool meshCad;            // mesh radio channel-activity-detection duty enabled
    bool wifiAllowed;        // Wi-Fi may be brought up in this profile
    float estDrawMa;         // estimated average current draw, mA
};

class PowerService final : public Service {
public:
    const char* name() override { return "power"; }
    // Stores the bus so setProfile() can publish. Does not change the current profile.
    void start(ServiceContext& ctx) override;

    // Switches profile and publishes "power.profile" with the profile name. Safe to call
    // before start(): the state changes but nothing is published (no bus yet).
    void setProfile(Profile p);
    Profile current() const { return current_; }
    const PowerProfile& profileConfig(Profile p) const;

    // Hours of runtime left at the CURRENT profile's estimated draw (batteryMah / estDrawMa).
    // Returns -1.0f (unknown) when batteryMah <= 0 or the profile's estDrawMa <= 0;
    // never divides by zero.
    float predictedHoursLeft(float batteryMah) const;

private:
    Profile current_ = Profile::Daily;
    ferrum::Bus* bus_ = nullptr;
};

}  // namespace totem
