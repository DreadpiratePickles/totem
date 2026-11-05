#include "core/armory/tracker.hpp"

namespace totem::armory {

std::optional<TrackerMatch> matchTracker(const BleAdv& adv) {
    for (const auto& sd : adv.serviceData) {
        if (sd.uuid == kDultServiceUuid) {
            // DULT: [Network ID][flags...]. Sim convention: flags = bytes[1], bit0 = near-owner.
            const bool nearOwner = sd.bytes.size() >= 2 && (sd.bytes[1] & 0x01);
            return TrackerMatch{TrackerType::Dult, !nearOwner};
        }
        if (sd.uuid == kFmdnServiceUuid) {
            const uint8_t frame = sd.bytes.empty() ? 0u : sd.bytes[0];
            if (frame == 0x40 || frame == 0x41) {
                return TrackerMatch{TrackerType::Fmdn, frame == 0x41};
            }
        }
    }
    if (adv.companyId && *adv.companyId == kAppleCompanyId && !adv.mfrData.empty() &&
        adv.mfrData[0] == kAppleFindMyType) {
        // Apple Find My status (sim convention): mfrData[1] bit0 = separated.
        const bool separated = adv.mfrData.size() >= 2 && (adv.mfrData[1] & 0x01);
        return TrackerMatch{TrackerType::AppleFindMy, separated};
    }
    return std::nullopt;
}

const char* trackerLabel(TrackerType t) {
    switch (t) {
        case TrackerType::Dult: return "DULT tracker";
        case TrackerType::Fmdn: return "Find My Device";
        case TrackerType::AppleFindMy: return "Find My (Apple)";
    }
    return "tracker";
}

}  // namespace totem::armory
