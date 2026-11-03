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

TEST(BleLlPhdr, TenBytePrefixThenFrame) {
    const auto out = wrapBleLlPhdr(ble(37, -60, {0x01}));
    ASSERT_EQ(out.size(), 11u);
    EXPECT_EQ(out[0], 0);     // adv ch 37 -> RF channel 0
    EXPECT_EQ(out[1], 0xC4);  // signal -60
    EXPECT_EQ(out[2], 0);     // noise
    EXPECT_EQ(out[3], 0);     // AA offenses
    EXPECT_EQ(out[4], 0xD6);
    EXPECT_EQ(out[5], 0xBE);
    EXPECT_EQ(out[6], 0x89);
    EXPECT_EQ(out[7], 0x8E);
    EXPECT_EQ(rdU16(out, 8), 0u);
    EXPECT_EQ(out[10], 0x01);
}

TEST(BleLlPhdr, AdvChannelsMapToRfChannelIndex) {
    EXPECT_EQ(wrapBleLlPhdr(ble(37, 0, {}))[0], 0);
    EXPECT_EQ(wrapBleLlPhdr(ble(38, 0, {}))[0], 12);
    EXPECT_EQ(wrapBleLlPhdr(ble(39, 0, {}))[0], 39);
}

TEST(Framers, EmptyFrameIsSafe) {
    const auto rt = wrapRadiotap(wifi(1, -80, {}));
    EXPECT_EQ(rt.size(), rdU16(rt, 2));
    EXPECT_EQ(rt[0], 0);
    const auto ll = wrapBleLlPhdr(ble(38, -80, {}));
    EXPECT_EQ(ll.size(), 10u);
}
