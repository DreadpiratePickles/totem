#include "core/armory/tracker.hpp"

#include <cstddef>
#include <vector>

namespace totem::armory {

namespace {

// All offsets below are relative to the bytes AFTER the 16-bit service UUID / company id, which the
// scan source has already stripped. Every read is preceded by a size check.

// DULT: [0] Network ID, [1] near-owner bit (LSB) + 7 reserved bits, then optional proprietary bytes.
std::optional<TrackerMatch> matchDult(const std::vector<uint8_t>& b) {
    if (b.size() < 2) return std::nullopt;  // both bytes are REQUIRED (Table 1)
    const bool nearOwner = (b[1] & 0x01) != 0;
    return TrackerMatch{TrackerType::Dult, !nearOwner};
}

// FHN: [0] frame type, then a 20- or 32-byte ephemeral identifier, then an optional hashed-flags byte.
std::optional<TrackerMatch> matchFhn(const std::vector<uint8_t>& b) {
    const size_t n = b.size();
    if (n != 1 + 20 && n != 1 + 20 + 1 && n != 1 + 32 && n != 1 + 32 + 1) return std::nullopt;
    if (b[0] != kFmdnFrameNormal && b[0] != kFmdnFrameUnwantedTracking) return std::nullopt;
    return TrackerMatch{TrackerType::Fmdn, b[0] == kFmdnFrameUnwantedTracking};
}

// Apple: [0] type 0x12, [1] payload length, then the payload. The length selects the state.
std::optional<TrackerMatch> matchApple(const std::vector<uint8_t>& b) {
    if (b.size() < 2 || b[0] != kAppleFindMyType) return std::nullopt;
    const size_t len = b[1];
    if (len != kAppleNearbyLen && len != kAppleSeparatedLen) return std::nullopt;
    if (b.size() - 2 < len) return std::nullopt;  // declared length runs past the data
    return TrackerMatch{TrackerType::AppleFindMy, len == kAppleSeparatedLen};
}

}  // namespace

std::optional<TrackerMatch> matchTracker(const BleAdv& adv) {
    // A malformed element is skipped, and a separated element wins over a near-owner one, so neither
    // can hide a separated tracker later in the same advert.
    std::optional<TrackerMatch> best;
    for (const auto& sd : adv.serviceData) {
        std::optional<TrackerMatch> m;
        if (sd.uuid == kDultServiceUuid) m = matchDult(sd.bytes);
        if (sd.uuid == kFmdnServiceUuid) m = matchFhn(sd.bytes);
        if (m && (!best || (m->separated && !best->separated))) best = m;
    }
    if (adv.companyId && *adv.companyId == kAppleCompanyId) {
        const auto m = matchApple(adv.mfrData);
        if (m && (!best || (m->separated && !best->separated))) best = m;
    }
    return best;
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
