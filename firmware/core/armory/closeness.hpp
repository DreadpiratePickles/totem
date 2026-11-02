#pragma once

// Shared RSSI -> proximity mapping (Foxhunter, Sentinel).
//
// Clamp rssi to [-100, -40] dBm, then map linearly -100 -> 0 and -40 -> 255:
//     closeness = round((clamp(rssi, -100, -40) + 100) * 255 / 60)
// Stronger (less negative) rssi => higher closeness. Pure integer math; both ends clamped.

#include <cstdint>

namespace totem::armory {

constexpr int kClosenessRssiMin = -100;  // maps to 0
constexpr int kClosenessRssiMax = -40;   // maps to 255

constexpr uint8_t rssiToCloseness(int rssi) {
    const int c = rssi < kClosenessRssiMin ? kClosenessRssiMin : (rssi > kClosenessRssiMax ? kClosenessRssiMax : rssi);
    const int span = kClosenessRssiMax - kClosenessRssiMin;  // 60
    return static_cast<uint8_t>(((c - kClosenessRssiMin) * 255 + span / 2) / span);
}

}  // namespace totem::armory
