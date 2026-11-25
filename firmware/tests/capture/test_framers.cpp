#include <gtest/gtest.h>

#include <cstdint>
#include <utility>
#include <vector>

#include "core/capture/ble_ll_phdr.hpp"
#include "core/capture/radiotap.hpp"

using namespace totem::capture;

namespace {
uint16_t rdU16(const std::vector<uint8_t>& b, size_t o) {
    return static_cast<uint16_t>(b[o] | (b[o + 1] << 8));
}
uint32_t rdU32(const std::vector<uint8_t>& b, size_t o) {
    return static_cast<uint32_t>(b[o]) | (static_cast<uint32_t>(b[o + 1]) << 8) |
           (static_cast<uint32_t>(b[o + 2]) << 16) | (static_cast<uint32_t>(b[o + 3]) << 24);
}
CapturedFrame wifi(uint8_t ch, int8_t rssi, std::vector<uint8_t> bytes) {
    return CapturedFrame{totem::armory::Band::Wifi24, ch, rssi, 0, std::move(bytes)};
}
CapturedFrame ble(uint8_t ch, int8_t rssi, std::vector<uint8_t> bytes) {
    return CapturedFrame{totem::armory::Band::Ble, ch, rssi, 0, std::move(bytes)};
}
}  // namespace

TEST(Radiotap, HeaderLayoutAndTrailingFrame) {
    const auto out = wrapRadiotap(wifi(6, -42, {0xAA, 0xBB}));
    ASSERT_GE(out.size(), 8u);
    EXPECT_EQ(out[0], 0);  // it_version
    EXPECT_EQ(out[1], 0);  // it_pad
    const uint16_t itLen = rdU16(out, 2);
    EXPECT_EQ(itLen, out.size() - 2);  // frame begins exactly at it_len
    EXPECT_EQ(rdU32(out, 4), 0x2Au);   // Flags | Channel | dBm signal
    EXPECT_EQ(out[8], 0);              // flags
    EXPECT_EQ(rdU16(out, 10), 2437u);  // 2407 + 6*5
    EXPECT_EQ(rdU16(out, 12), 0u);     // channel flags
    EXPECT_EQ(out[14], 0xD6);          // dBm signal = -42
    EXPECT_EQ(itLen, 15u);
    EXPECT_EQ(out[itLen], 0xAA);
    EXPECT_EQ(out[itLen + 1], 0xBB);
    EXPECT_EQ(out[out.size() - 2], 0xAA);
    EXPECT_EQ(out[out.size() - 1], 0xBB);
}

TEST(Radiotap, Channel14UsesSpecialFrequency) {
    const auto out = wrapRadiotap(wifi(14, -1, {}));
    EXPECT_EQ(rdU16(out, 10), 2484u);
}

TEST(BleLlPhdr, PhdrThenAccessAddressPduAndCrc) {
    const std::vector<uint8_t> pdu = {0x01, 0x02, 0x03};
    const auto out = wrapBleLlPhdr(ble(37, -60, pdu));
    // 10 PHDR + 4 AA + len(PDU) + 3 CRC.
    ASSERT_EQ(out.size(), 10u + 4u + pdu.size() + 3u);
    EXPECT_EQ(out[0], 0);     // adv ch 37 -> RF channel 0
    EXPECT_EQ(out[1], 0xC4);  // signal -60
    EXPECT_EQ(out[2], 0);     // noise
    EXPECT_EQ(out[3], 0);     // AA offenses
    EXPECT_EQ(rdU32(out, 4), 0x8E89BED6u);  // reference AA
    // Flags: dewhitened | signal-power-valid | reference-AA-valid. CRC-valid bit NOT set.
    EXPECT_EQ(rdU16(out, 8), 0x0013u);

    // LE packet: AA (little-endian D6 BE 89 8E), then the PDU, then the CRC.
    EXPECT_EQ(rdU32(out, 10), 0x8E89BED6u);
    EXPECT_EQ(out[14], 0x01);
    EXPECT_EQ(out[15], 0x02);
    EXPECT_EQ(out[16], 0x03);
    // The trailing 3 bytes are exactly bleAdvCrc24(pdu), little-endian.
    const uint32_t crc = bleAdvCrc24(pdu);
    EXPECT_EQ(out[17], crc & 0xFF);
    EXPECT_EQ(out[18], (crc >> 8) & 0xFF);
    EXPECT_EQ(out[19], (crc >> 16) & 0xFF);
}

TEST(BleLlPhdr, AdvChannelsMapToRfChannelIndex) {
    EXPECT_EQ(wrapBleLlPhdr(ble(37, 0, {}))[0], 0);
    EXPECT_EQ(wrapBleLlPhdr(ble(38, 0, {}))[0], 12);
    EXPECT_EQ(wrapBleLlPhdr(ble(39, 0, {}))[0], 39);
}

TEST(BleLlPhdr, Crc24IsDeterministicAnd24Bit) {
    const std::vector<uint8_t> pdu = {0x42, 0x00, 0xAA, 0xBB, 0xCC};
    const uint32_t a = bleAdvCrc24(pdu);
    EXPECT_EQ(a, bleAdvCrc24(pdu));          // deterministic
    EXPECT_EQ(a & 0xFF000000u, 0u);          // fits in 24 bits
    // A single-bit change in the PDU changes the CRC (basic sanity of the LFSR).
    std::vector<uint8_t> flipped = pdu;
    flipped[0] ^= 0x01;
    EXPECT_NE(bleAdvCrc24(flipped), a);
}

TEST(Framers, EmptyFrameIsSafe) {
    const auto rt = wrapRadiotap(wifi(1, -80, {}));
    EXPECT_EQ(rt.size(), rdU16(rt, 2));
    EXPECT_EQ(rt[0], 0);
    // Empty PDU still yields PHDR(10) + AA(4) + CRC(3).
    const auto ll = wrapBleLlPhdr(ble(38, -80, {}));
    EXPECT_EQ(ll.size(), 17u);
}

// Bluetooth Core, Vol 6 Part B 3.1.1, written as the spec draws it: a 24-bit LFSR with taps
// 0x00065B, preset 0x555555, data LSB first, sent from position 23 down. Deliberately not the
// reflected form the production code uses.
namespace {
uint32_t specCrc24OnAir(const std::vector<uint8_t>& pdu) {
    uint32_t lfsr = 0x555555;
    for (uint8_t byte : pdu) {
        for (int b = 0; b < 8; ++b) {
            const uint32_t fb = ((lfsr >> 23) ^ (byte >> b)) & 1u;
            lfsr = (lfsr << 1) & 0xFFFFFF;
            if (fb) lfsr ^= 0x00065B;
        }
    }
    uint32_t onAir = 0;  // the first bit sent (position 23) is bit 0 of the first byte
    for (int i = 0; i < 24; ++i) onAir |= ((lfsr >> (23 - i)) & 1u) << i;
    return onAir;
}
}  // namespace

TEST(BleLlPhdr, Crc24MatchesTheSpecLfsr) {
    for (const std::vector<uint8_t>& pdu :
         {std::vector<uint8_t>{}, std::vector<uint8_t>{0x40, 0x06, 1, 2, 3, 4, 5, 6},
          std::vector<uint8_t>{0x00, 0x09, 0xA6, 0xA5, 0xA4, 0xA3, 0xA2, 0xC1, 0x01, 0x02, 0x03},
          std::vector<uint8_t>(39, 0xFF)}) {
        EXPECT_EQ(bleAdvCrc24(pdu), specCrc24OnAir(pdu)) << pdu.size();
    }
}
