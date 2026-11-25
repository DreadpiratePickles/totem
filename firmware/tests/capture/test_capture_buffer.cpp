#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "core/capture/capture_buffer.hpp"
#include "core/capture/pcap_writer.hpp"

using namespace totem::capture;

namespace {
uint32_t rdU32(const std::vector<uint8_t>& b, size_t o) {
    return static_cast<uint32_t>(b[o]) | (static_cast<uint32_t>(b[o + 1]) << 8) |
           (static_cast<uint32_t>(b[o + 2]) << 16) | (static_cast<uint32_t>(b[o + 3]) << 24);
}

std::vector<uint8_t> pkt(size_t n, uint8_t fill) { return std::vector<uint8_t>(n, fill); }

// Walk the records of a pcap, returning each record's packet bytes.
std::vector<std::vector<uint8_t>> walk(const std::vector<uint8_t>& pcap) {
    std::vector<std::vector<uint8_t>> out;
    size_t off = 24;
    while (off + 16 <= pcap.size()) {
        const uint32_t incl = rdU32(pcap, off + 8);
        off += 16;
        EXPECT_LE(off + incl, pcap.size());
        out.emplace_back(pcap.begin() + off, pcap.begin() + off + incl);
        off += incl;
    }
    EXPECT_EQ(off, pcap.size());
    return out;
}
}  // namespace

TEST(CaptureBuffer, AppendGrowsCountAndBytes) {
    CaptureBuffer b(kLinktypeRadiotap);
    b.append(1000, pkt(10, 0xAA));
    b.append(2000, pkt(25, 0xBB));
    EXPECT_EQ(b.frameCount(), 2u);
    EXPECT_EQ(b.byteCount(), 35u);
}

TEST(CaptureBuffer, EvictsOldestToHoldBudget) {
    CaptureBuffer b(kLinktypeRadiotap, 100);
    for (uint8_t i = 1; i <= 5; ++i) b.append(i * 1000u, pkt(40, i));
    // 40-byte records, budget 100 -> at most 2 retained (80 bytes).
    EXPECT_LE(b.byteCount(), 100u);
    EXPECT_EQ(b.frameCount(), 2u);
    EXPECT_EQ(b.byteCount(), 80u);

    const auto recs = walk(b.exportPcap());
    ASSERT_EQ(recs.size(), 2u);
    EXPECT_EQ(recs[0], pkt(40, 4));  // oldest retained
    EXPECT_EQ(recs[1], pkt(40, 5));  // newest
}

TEST(CaptureBuffer, EvictsMultipleForLargerRecord) {
    CaptureBuffer b(kLinktypeRadiotap, 100);
    b.append(1, pkt(30, 1));
    b.append(2, pkt(30, 2));
    b.append(3, pkt(30, 3));
    b.append(4, pkt(80, 4));  // needs both older 30s gone (30+80>100 -> evict until 20+80)
    EXPECT_LE(b.byteCount(), 100u);
    EXPECT_EQ(b.frameCount(), 1u);
    EXPECT_EQ(b.byteCount(), 80u);
}

TEST(CaptureBuffer, ExportIsValidPcapForRetained) {
    CaptureBuffer b(kLinktypeBleLlPhdr, 100);
    b.append(1500000, pkt(40, 1));
    b.append(2500000, pkt(40, 2));
    b.append(3500000, pkt(40, 3));  // evicts #1

    const auto pcap = b.exportPcap();
    ASSERT_GE(pcap.size(), 24u);
    EXPECT_EQ(pcap[0], 0xD4);
    EXPECT_EQ(pcap[1], 0xC3);
    EXPECT_EQ(pcap[2], 0xB2);
    EXPECT_EQ(pcap[3], 0xA1);
    EXPECT_EQ(rdU32(pcap, 20), kLinktypeBleLlPhdr);

    const auto recs = walk(pcap);
    ASSERT_EQ(recs.size(), 2u);
    EXPECT_EQ(recs[0], pkt(40, 2));
    EXPECT_EQ(recs[1], pkt(40, 3));
    // Timestamps travel with the records (first retained is 2.5 s).
    EXPECT_EQ(rdU32(pcap, 24), 2u);
    EXPECT_EQ(rdU32(pcap, 28), 500000u);
}

TEST(CaptureBuffer, ExportEmptyIsGlobalHeaderOnly) {
    CaptureBuffer b(kLinktypeRadiotap);
    const auto pcap = b.exportPcap();
    EXPECT_EQ(pcap.size(), 24u);
    EXPECT_EQ(rdU32(pcap, 20), kLinktypeRadiotap);
}

TEST(CaptureBuffer, OversizeRecordDropped) {
    CaptureBuffer b(kLinktypeRadiotap, 100);
    b.append(1, pkt(200, 9));
    EXPECT_EQ(b.frameCount(), 0u);
    EXPECT_EQ(b.byteCount(), 0u);
}

TEST(CaptureBuffer, OversizeRecordDoesNotEvictExisting) {
    CaptureBuffer b(kLinktypeRadiotap, 100);
    b.append(1, pkt(40, 1));
    b.append(2, pkt(200, 9));
    EXPECT_EQ(b.frameCount(), 1u);
    EXPECT_EQ(b.byteCount(), 40u);
}

TEST(CaptureBuffer, ExactFitIsRetained) {
    CaptureBuffer b(kLinktypeRadiotap, 100);
    b.append(1, pkt(50, 1));
    b.append(2, pkt(50, 2));
    EXPECT_EQ(b.frameCount(), 2u);
    EXPECT_EQ(b.byteCount(), 100u);
}

TEST(CaptureBuffer, Clear) {
    CaptureBuffer b(kLinktypeRadiotap);
    b.append(1, pkt(10, 1));
    b.append(2, pkt(10, 2));
    b.clear();
    EXPECT_EQ(b.frameCount(), 0u);
    EXPECT_EQ(b.byteCount(), 0u);
    EXPECT_EQ(b.exportPcap().size(), 24u);
}

TEST(CaptureBuffer, TinyFramesAreBoundedByCount) {
    CaptureBuffer b(kLinktypeRadiotap);
    for (size_t i = 0; i < CaptureBuffer::kMaxRecords + 10; ++i) b.append(i, pkt(1, 0));
    EXPECT_EQ(b.frameCount(), CaptureBuffer::kMaxRecords);
    EXPECT_EQ(b.byteCount(), CaptureBuffer::kMaxRecords);
}

TEST(CaptureBuffer, PcapngCommentsAreBoundedInTotal) {
    CaptureBuffer b(kLinktypeRadiotap);
    const totem::armory::Mac m{1, 2, 3, 4, 5, 6};
    for (size_t i = 0; i < CaptureBuffer::kMaxRecords; ++i) b.append(i, pkt(4, 0), m);
    const auto with = b.exportPcapng([](const totem::armory::Mac&) { return std::string(256, 'x'); });
    const auto without = b.exportPcapng([](const totem::armory::Mac&) { return std::string(); });
    EXPECT_GT(with.size(), without.size());
    EXPECT_LE(with.size() - without.size(), CaptureBuffer::kMaxCommentBytesTotal * 2);
}
