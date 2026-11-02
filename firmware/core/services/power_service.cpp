#include "core/services/power_service.hpp"

#include <cstddef>
#include <string>

namespace totem {

namespace {

// Phase-0 ESTIMATES. These estDrawMa figures are engineering guesses, not measurements;
// they must be replaced by values measured on real hardware (spec open risk #1).
// Ordering is what matters for now: Daily is the lowest of the active-display modes
// (Daily/Expedition/Sentinel), and Sleep is lowest overall.
//   Daily      - baseline AOD + mesh CAD, Wi-Fi off.
//   Expedition - dimmer, slower AOD and lower sensor rate stretch the battery. NOTE: the
//                brief suggested ~5 mA, which would put it below Daily and break the
//                "Daily is lowest among active-display modes" rule, so it is set to 9.
//   Sentinel   - Wi-Fi up and mesh CAD off; costly.
//   Sleep      - display dark, minimal sensors.
// Indexed by static_cast<size_t>(Profile); keep in enum order.
//                      bright refresh sensorHz cad    wifi   estDrawMa
constexpr PowerProfile kProfiles[] = {
    /* Daily      */ {40,  250,  25, true,  false,  8.0f},
    /* Expedition */ {25, 1000,  10, true,  false,  9.0f},
    /* Sentinel   */ {40,  250,  25, false, true,  30.0f},
    /* Sleep      */ { 0,    0,   5, true,  false,  2.0f},
};
static_assert(sizeof(kProfiles) / sizeof(kProfiles[0]) == 4, "one entry per Profile");

const char* profileName(Profile p) {
    switch (p) {
        case Profile::Daily: return "Daily";
        case Profile::Expedition: return "Expedition";
        case Profile::Sentinel: return "Sentinel";
        case Profile::Sleep: return "Sleep";
    }
    return "Daily";
}

}  // namespace

void PowerService::start(ServiceContext& ctx) { bus_ = &ctx.bus; }

void PowerService::setProfile(Profile p) {
    current_ = p;
    if (bus_) {
        bus_->publish(ferrum::Event{"power.profile", std::string(profileName(p))});
    }
}

const PowerProfile& PowerService::profileConfig(Profile p) const {
    return kProfiles[static_cast<std::size_t>(p)];
}

float PowerService::predictedHoursLeft(float batteryMah) const {
    const float draw = profileConfig(current_).estDrawMa;
    if (!(draw > 0.0f) || !(batteryMah > 0.0f)) return -1.0f;  // also rejects NaN
    return batteryMah / draw;
}

}  // namespace totem
