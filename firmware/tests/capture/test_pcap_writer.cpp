#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "core/capture/pcap_writer.hpp"

using namespace totem::capture;

namespace {
uint32_t rdU32(const std::vector<uint8_t>& b, size_t o) {
    return static_cast<uint32_t>(b[o]) | (static_cast<uint32_t>(b[o + 1]) << 8) |
           (static_cast<uint32_t>(b[o + 2]) << 16) | (static_cast<uint32_t>(b[o + 3]) << 24);
}
}  // namespace

TEST(PcapWriter, GlobalHeaderBytesExact) {
    PcapWriter w(kLinktypeRadiotap);
    const std::vector<uint8_t> expected = {
        0xD4, 0xC3, 0xB2, 0xA1,  // magic
        0x02, 0x00, 0x04, 0x00,  // version 2.4
        0x00, 0x00, 0x00, 0x00,  // thiszone
        0x00, 0x00, 0x00, 0x00,  // sigfigs
        0xFF, 0xFF, 0x00, 0x00,  // snaplen 65535
        0x7F, 0x00, 0x00, 0x00,  // network 127
    };
    ASSERT_EQ(w.bytes().size(), 24u);
    EXPECT_EQ(w.bytes(), expected);
    EXPECT_EQ(w.recordCount(), 0u);
}

TEST(PcapWriter, BleLinktypeEncodedLittleEndian) {
    PcapWriter w(kLinktypeBleLlPhdr);
    ASSERT_EQ(w.bytes().size(), 24u);
    EXPECT_EQ(w.bytes()[20], 0x00);
    EXPECT_EQ(w.bytes()[21], 0x01);  // 256 = 0x0100 LE
    EXPECT_EQ(w.bytes()[22], 0x00);
    EXPECT_EQ(w.bytes()[23], 0x00);
}

TEST(PcapWriter, RecordRoundTrips) {
    PcapWriter w(kLinktypeRadiotap);
    const std::vector<uint8_t> pkt = {0xDE, 0xAD, 0xBE, 0xEF};
    w.append(1500000, pkt);  // 1.5 s

    EXPECT_EQ(w.recordCount(), 1u);
    ASSERT_EQ(w.bytes().size(), 24u + 16u + 4u);
    EXPECT_EQ(rdU32(w.bytes(), 24), 1u);       // ts_sec
    EXPECT_EQ(rdU32(w.bytes(), 28), 500000u);  // ts_usec
    EXPECT_EQ(rdU32(w.bytes(), 32), 4u);       // incl_len
    EXPECT_EQ(rdU32(w.bytes(), 36), 4u);       // orig_len
    EXPECT_EQ(w.bytes()[40], 0xDE);
    EXPECT_EQ(w.bytes()[41], 0xAD);
    EXPECT_EQ(w.bytes()[42], 0xBE);
    EXPECT_EQ(w.bytes()[43], 0xEF);
}

TEST(PcapWriter, TimestampSplitLargeValue) {
    PcapWriter w(kLinktypeRadiotap);
    // 4000000123456 us = 4000000 s + 123456 us
    w.append(4000000123456ULL, {0x01});
    EXPECT_EQ(rdU32(w.bytes(), 24), 4000000u);
    EXPECT_EQ(rdU32(w.bytes(), 28), 123456u);
}

TEST(PcapWriter, MultipleRecordsConcatenate) {
    PcapWriter w(kLinktypeBleLlPhdr);
    w.append(1000, {1, 2, 3});
    w.append(2000001, {4, 5, 6, 7, 8});
    EXPECT_EQ(w.recordCount(), 2u);
    EXPECT_EQ(w.bytes().size(), 24u + (16u + 3u) + (16u + 5u));
    // second record header at 24 + 19 = 43
    EXPECT_EQ(rdU32(w.bytes(), 43), 2u);
    EXPECT_EQ(rdU32(w.bytes(), 47), 1u);
    EXPECT_EQ(rdU32(w.bytes(), 51), 5u);
    EXPECT_EQ(rdU32(w.bytes(), 55), 5u);
    EXPECT_EQ(w.bytes()[59], 4);
}
