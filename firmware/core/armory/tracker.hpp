#pragma once

// Unwanted-tracker (AirTag-style) identification for TrackerWatch. `separated` = the accessory is AWAY
// from its owner (the alert-worthy case: it may be following you). Anything in range can broadcast
// these bytes, so every length is checked and a malformed element is not a match.
//
// DULT (service data 0xFCB2): byte 0 = Network ID; byte 1 = near-owner bit in the LEAST SIGNIFICANT
//   bit (1 = near owner, 0 = separated) + 7 reserved bits. Reserved bits and the optional proprietary
//   payload are ignored.
//   Source: draft-ietf-dult-accessory-protocol-01, Table 1 and section 3.9.
// Google Find Hub / FMDN (service data 0xFEAA): byte 0 = 0x40 normal or 0x41 unwanted-tracking
//   protection mode; then a 20- or 32-byte ephemeral identifier; then an optional hashed-flags byte.
//   Source: developers.google.com/nearby/fast-pair/specifications/extensions/fmdn, Tables 16 and 17,
//   which also maps that mode to the DULT "separated" state.
// Apple Find My (manufacturer data, company 0x004C): byte 0 = type 0x12; byte 1 = payload length.
//   0x19 = the 25-byte separated payload (status, 22 key bytes, key bits, hint).
//   0x02 = the 2-byte nearby payload (status, key bits; no key).
//   Sources: OpenHaystack Firmware/ESP32/main/openhaystack_main.c and arXiv:2202.11813 section 2.2
//   (0x19 layout and the two states); furiousMAC/continuity packet-bthci_cmd.c (both lengths);
//   AirGuard AppleFindMy.kt (length 0x19 = offline). These are reverse-engineered: Apple's own
//   accessory specification was not available to check. The status byte (battery, device type,
//   maintained bit) is not used.

#include <cstdint>
#include <optional>

#include "core/armory/observation.hpp"

namespace totem::armory {

inline constexpr uint16_t kDultServiceUuid = 0xFCB2;
inline constexpr uint16_t kFmdnServiceUuid = 0xFEAA;
inline constexpr uint8_t kFmdnFrameNormal = 0x40;
inline constexpr uint8_t kFmdnFrameUnwantedTracking = 0x41;
inline constexpr uint16_t kAppleCompanyId = 0x004C;
inline constexpr uint8_t kAppleFindMyType = 0x12;
inline constexpr uint8_t kAppleNearbyLen = 0x02;
inline constexpr uint8_t kAppleSeparatedLen = 0x19;

enum class TrackerType : uint8_t { Dult, Fmdn, AppleFindMy };

struct TrackerMatch {
    TrackerType type;
    bool separated;  // true = away from its owner (alert-worthy)
};

std::optional<TrackerMatch> matchTracker(const BleAdv& adv);
const char* trackerLabel(TrackerType t);  // short display name

}  // namespace totem::armory
