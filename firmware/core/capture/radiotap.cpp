#include "core/capture/radiotap.hpp"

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

constexpr uint8_t kItVersion = 0;
constexpr uint8_t kItPad = 0;
constexpr uint32_t kPresentFlags = 1u << 1;
constexpr uint32_t kPresentChannel = 1u << 3;
constexpr uint32_t kPresentDbmSignal = 1u << 5;
constexpr uint32_t kItPresent = kPresentFlags | kPresentChannel | kPresentDbmSignal;  // 0x2A
constexpr uint16_t kHeaderLen = 15;

// 2.4 GHz channel -> centre frequency in MHz. Channel 14 is the 2484 MHz special case.
uint16_t channelToMhz(uint8_t channel) {
    if (channel == 14) return 2484;
    return static_cast<uint16_t>(2407 + static_cast<unsigned>(channel) * 5);
}

}  // namespace

std::vector<uint8_t> wrapRadiotap(const CapturedFrame& frame) {
    std::vector<uint8_t> out;
    out.reserve(kHeaderLen + frame.bytes.size());
    out.push_back(kItVersion);                // [0]
    out.push_back(kItPad);                    // [1]
    putU16(out, kHeaderLen);                  // [2..4)
    putU32(out, kItPresent);                  // [4..8)
    out.push_back(0);                         // [8]  Flags
    out.push_back(0);                         // [9]  pad to 2-byte alignment for Channel
    putU16(out, channelToMhz(frame.channel)); // [10..12) frequency
    putU16(out, 0);                           // [12..14) channel flags
    out.push_back(static_cast<uint8_t>(frame.rssi));  // [14] dBm antenna signal (s8)
    out.insert(out.end(), frame.bytes.begin(), frame.bytes.end());
    return out;
}

}  // namespace totem::capture
