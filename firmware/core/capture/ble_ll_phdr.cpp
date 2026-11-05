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

// Flags (bit values per LINKTYPE_BLUETOOTH_LE_LL_WITH_PHDR). We assert only what is actually true
// of a simulator-decoded advertising PDU:
//   0x0001 dewhitened            -- frame.bytes are the decoded (dewhitened) PDU.
//   0x0002 signal power valid    -- byte [1] carries frame.rssi.
//   0x0010 reference AA valid    -- the advertising AA below is authoritative for adv channels.
// The CRC-checked (0x0400) / CRC-valid (0x0800) bits are deliberately LEFT CLEAR: we synthesize a
// CRC with the standard algorithm (bleAdvCrc24) so the frame is well-formed, but have no captured
// hardware to validate the bit-ordering against, so we do not claim it was checked.
constexpr uint16_t kFlags = 0x0001 | 0x0002 | 0x0010;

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

uint32_t bleAdvCrc24(const std::vector<uint8_t>& pdu) {
    // BLE LE CRC-24: polynomial x^24+x^10+x^9+x^6+x^4+x^3+x+1, processed LSB-first with the
    // reversed polynomial 0xDA6000. The CRCInit for advertising-channel PDUs is 0x555555.
    constexpr uint32_t kRevPoly = 0xDA6000;
    uint32_t state = 0x555555;
    for (uint8_t byte : pdu) {
        for (int b = 0; b < 8; ++b) {
            const uint32_t feedback = (state ^ byte) & 1u;
            state >>= 1;
            if (feedback) state ^= kRevPoly;
            byte >>= 1;
        }
    }
    return state & 0xFFFFFFu;
}

std::vector<uint8_t> wrapBleLlPhdr(const CapturedFrame& frame) {
    std::vector<uint8_t> out;
    out.reserve(kHeaderLen + 4 + frame.bytes.size() + 3);
    out.push_back(toRfChannel(frame.channel));        // [0]
    out.push_back(static_cast<uint8_t>(frame.rssi));  // [1] signal power (s8)
    out.push_back(0);                                 // [2] noise power
    out.push_back(0);                                 // [3] access-address offenses
    putU32(out, kAdvAccessAddress);                   // [4..8)  reference AA
    putU16(out, kFlags);                              // [8..10) flags

    // The LE packet proper: Access Address || PDU || CRC-24. Earlier this emitted the PDU alone,
    // so a linktype-256 decoder read the first 4 PDU bytes as the AA and the last 3 as the CRC,
    // misaligning every field. The AA (little-endian D6 BE 89 8E) and the CRC frame it correctly.
    putU32(out, kAdvAccessAddress);
    out.insert(out.end(), frame.bytes.begin(), frame.bytes.end());
    const uint32_t crc = bleAdvCrc24(frame.bytes);
    out.push_back(static_cast<uint8_t>(crc & 0xFF));
    out.push_back(static_cast<uint8_t>((crc >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((crc >> 16) & 0xFF));
    return out;
}

}  // namespace totem::capture
