#pragma once

// Unwanted-tracker (AirTag-style) identification for TrackerWatch. Detects the three deployed
// standards by their BLE advertising signatures:
//   DULT (cross-platform)  : Service-Data AD, UUID 0xFCB2 (kDultServiceUuid).
//   Google Find My / FMDN  : Service-Data AD, UUID 0xFEAA, frame type 0x40 (normal) / 0x41
//                            (unwanted-tracking mode).
//   Apple Find My          : manufacturer data, company 0x004C, type byte 0x12.
//
// `separated` = the accessory is AWAY from its owner (the alert-worthy case: it may be following
// you). For DULT it is the inverse of the near-owner bit; for FMDN it is frame 0x41; for Apple it is
// the Find My status.
//
// NOTE: the UUID / company / frame-type identification is per the published standards. The sub-byte
// near-owner / status BIT positions below are a documented SIMULATOR CONVENTION and must be verified
// against the DULT / FMDN / Find My specs before hardware.

#include <cstdint>
#include <optional>

#include "core/armory/observation.hpp"

namespace totem::armory {

inline constexpr uint16_t kDultServiceUuid = 0xFCB2;
inline constexpr uint16_t kFmdnServiceUuid = 0xFEAA;
inline constexpr uint16_t kAppleCompanyId = 0x004C;
inline constexpr uint8_t kAppleFindMyType = 0x12;

enum class TrackerType : uint8_t { Dult, Fmdn, AppleFindMy };

struct TrackerMatch {
    TrackerType type;
    bool separated;  // true = away from its owner (alert-worthy)
};

std::optional<TrackerMatch> matchTracker(const BleAdv& adv);
const char* trackerLabel(TrackerType t);  // short display name

}  // namespace totem::armory
