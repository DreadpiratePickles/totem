#include "core/armory/ble_fingerprint.hpp"

#include <algorithm>
#include <vector>

namespace totem::armory {

namespace {

constexpr uint32_t kFnvOffset = 2166136261u;
constexpr uint32_t kFnvPrime = 16777619u;

void mix(uint32_t& h, uint8_t b) {
    h ^= b;
    h *= kFnvPrime;
}

void mix16(uint32_t& h, uint16_t v) {
    mix(h, static_cast<uint8_t>(v & 0xFF));
    mix(h, static_cast<uint8_t>(v >> 8));
}

}  // namespace

uint32_t adStructureFingerprint(const BleAdv& adv) {
    uint32_t h = kFnvOffset;

    // Manufacturer company id (presence + value): stable per vendor. Content is NOT mixed -- it
    // usually carries the rotating identifier -- but its length is a stable shape cue.
    mix(h, adv.companyId ? 1 : 0);
    if (adv.companyId) mix16(h, *adv.companyId);
    mix16(h, static_cast<uint16_t>(std::min<size_t>(adv.mfrData.size(), 0xFFFF)));

    // Service UUIDs, order-independent: sort a copy so advertising-order jitter does not change the
    // fingerprint.
    {
        std::vector<uint16_t> u = adv.serviceUuids;
        std::sort(u.begin(), u.end());
        mix16(h, static_cast<uint16_t>(u.size()));
        for (uint16_t x : u) mix16(h, x);
    }

    // Service-data UUIDs (shape only, not their bytes -- those rotate), also order-independent.
    {
        std::vector<uint16_t> u;
        u.reserve(adv.serviceData.size());
        for (const auto& sd : adv.serviceData) u.push_back(sd.uuid);
        std::sort(u.begin(), u.end());
        mix16(h, static_cast<uint16_t>(u.size()));
        for (uint16_t x : u) mix16(h, x);
    }

    // Local name: often the device model, fairly stable.
    mix16(h, static_cast<uint16_t>(std::min<size_t>(adv.name.size(), 0xFFFF)));
    for (char c : adv.name) mix(h, static_cast<uint8_t>(c));

    // Optional-field shape: whether TX power is present, and the PHY.
    mix(h, adv.txPower ? 1 : 0);
    mix(h, static_cast<uint8_t>(adv.phy));

    return h;
}

std::string fingerprintTag(uint32_t fp) {
    static const char* kHex = "0123456789abcdef";
    std::string s = "~";
    for (int shift = 28; shift >= 0; shift -= 4) s.push_back(kHex[(fp >> shift) & 0xF]);
    return s;
}

}  // namespace totem::armory
