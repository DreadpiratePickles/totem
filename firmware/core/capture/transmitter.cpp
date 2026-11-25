#include "core/capture/transmitter.hpp"

#include <algorithm>
#include <cstddef>

namespace totem::capture {

namespace {

constexpr size_t kWifiAddr2Off = 10;
constexpr size_t kBleAdvAOff = 2;
constexpr size_t kMacLen = 6;

bool bleStartsWithAdvA(uint8_t pduType) {
    switch (pduType) {
        case 0x00:  // ADV_IND
        case 0x01:  // ADV_DIRECT_IND
        case 0x02:  // ADV_NONCONN_IND
        case 0x04:  // SCAN_RSP
        case 0x06:  // ADV_SCAN_IND
            return true;
        default:
            return false;
    }
}

}  // namespace

std::optional<armory::Mac> transmitterOf(const CapturedFrame& frame) {
    const auto& b = frame.bytes;
    armory::Mac mac{};
    if (frame.band == Band::Wifi24) {
        if (b.size() < kWifiAddr2Off + kMacLen) return std::nullopt;
        const uint8_t type = b[0] & 0x0C;  // 0x00 management, 0x08 data
        if (type != 0x00 && type != 0x08) return std::nullopt;
        std::copy_n(b.begin() + kWifiAddr2Off, kMacLen, mac.begin());
        return mac;
    }
    if (b.size() < kBleAdvAOff + kMacLen || !bleStartsWithAdvA(b[0] & 0x0F)) return std::nullopt;
    std::reverse_copy(b.begin() + kBleAdvAOff, b.begin() + kBleAdvAOff + kMacLen, mac.begin());
    return mac;
}

}  // namespace totem::capture
