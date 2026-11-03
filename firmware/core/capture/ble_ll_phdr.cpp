#include "core/capture/ble_ll_phdr.hpp"

namespace totem::capture {

namespace {

void putU16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void putU32(std::vector<uint8_t>& out, uint32_t v) {
    putU16(out, static_cast<uint16_t>(v & 0xFFFF));
    putU16(out, static_cast<uint16_t>((v >> 16) & 0xFFFF));
}

constexpr uint32_t kAdvAccessAddress = 0x8E89BED6;
constexpr size_t kHeaderLen = 10;

// BLE channel number -> RF channel index (0 = 2402 MHz). Adv channels sit at the band edges
// and middle: 37 = 2402 (0), 38 = 2426 (12), 39 = 2480 (39). Others pass through.
uint8_t toRfChannel(uint8_t channel) {
    switch (channel) {
        case 37: return 0;
        case 38: return 12;
        case 39: return 39;
        default: return channel;
    }
}

}  // namespace

std::vector<uint8_t> wrapBleLlPhdr(const CapturedFrame& frame) {
    std::vector<uint8_t> out;
    out.reserve(kHeaderLen + frame.bytes.size());
    out.push_back(toRfChannel(frame.channel));          // [0]
    out.push_back(static_cast<uint8_t>(frame.rssi));    // [1] signal power (s8)
    out.push_back(0);                                   // [2] noise power
    out.push_back(0);                                   // [3] access-address offenses
    putU32(out, kAdvAccessAddress);                     // [4..8)
    putU16(out, 0);                                     // [8..10) flags
    out.insert(out.end(), frame.bytes.begin(), frame.bytes.end());
    return out;
}

}  // namespace totem::capture
