#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "core/capture/capture_buffer.hpp"
#include "core/capture/pcap_writer.hpp"
#include "core/capture/pcapng_writer.hpp"
#include "core/capture/transmitter.hpp"

using namespace totem::capture;
using totem::armory::Band;
using totem::armory::Mac;

namespace {

uint16_t rdU16(const std::vector<uint8_t>& b, size_t o) {
    return static_cast<uint16_t>(b.at(o) | (b.at(o + 1) << 8));
}
uint32_t rdU32(const std::vector<uint8_t>& b, size_t o) {
    return static_cast<uint32_t>(rdU16(b, o)) | (static_cast<uint32_t>(rdU16(b, o + 2)) << 16);
}

struct Block {
    uint32_t type;
    std::vector<uint8_t> body;
};

// Independent reader: walks the generic block structure and checks both length fields, the 4-byte
// alignment, and that the file ends exactly on a block boundary.
std::vector<Block> blocks(const std::vector<uint8_t>& f) {
    std::vector<Block> out;
    size_t off = 0;
    while (off < f.size()) {
        const uint32_t len = rdU32(f, off + 4);
        EXPECT_EQ(len % 4, 0u);
        EXPECT_GE(len, 12u);
        if (len < 12 || off + len > f.size()) {
            ADD_FAILURE() << "bad block length " << len << " at " << off;
            return out;
        }
        EXPECT_EQ(rdU32(f, off + len - 4), len);
        out.push_back({rdU32(f, off), {f.begin() + off + 8, f.begin() + off + len - 4}});
        off += len;
    }
    return out;
}

// The opt_comment of an EPB body, or "" when it has no options.
std::string commentOf(const std::vector<uint8_t>& epb) {
    const uint32_t cap = rdU32(epb, 12);
    size_t off = 20 + (cap + 3) / 4 * 4;
    if (off == epb.size()) return "";
    EXPECT_EQ(rdU16(epb, off), 1u);  // opt_comment
    const uint16_t len = rdU16(epb, off + 2);
    std::string s(epb.begin() + off + 4, epb.begin() + off + 4 + len);
    off += 4 + (len + 3u) / 4 * 4;
    EXPECT_EQ(rdU32(epb, off), 0u);  // opt_endofopt, length 0
    EXPECT_EQ(off + 4, epb.size());
    return s;
}

std::vector<uint8_t> dataOf(const std::vector<uint8_t>& epb) {
    const uint32_t cap = rdU32(epb, 12);
    return {epb.begin() + 20, epb.begin() + 20 + cap};
}

}  // namespace

// Section Header Block (draft-ietf-opsawg-pcapng section 4.1) + Interface Description Block (4.2).
TEST(PcapngWriter, HeaderBlocksBytesExact) {
    PcapngWriter w(kLinktypeBleLlPhdr);
    const std::vector<uint8_t> expected = {
        0x0A, 0x0D, 0x0D, 0x0A, 0x1C, 0x00, 0x00, 0x00, 0x4D, 0x3C, 0x2B, 0x1A,  // SHB, 28, magic
        0x01, 0x00, 0x00, 0x00,                                                  // version 1.0
        0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x1C, 0x00, 0x00, 0x00,  // length unknown
        0x01, 0x00, 0x00, 0x00, 0x14, 0x00, 0x00, 0x00,                          // IDB, 20
        0x00, 0x01, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00,                          // linktype 256, snaplen 65535
        0x14, 0x00, 0x00, 0x00,
    };
    EXPECT_EQ(w.bytes(), expected);
    EXPECT_EQ(w.recordCount(), 0u);
}

// Enhanced Packet Block (4.3) with a comment option (3.5), byte for byte.
TEST(PcapngWriter, PacketWithCommentBytesExact) {
    PcapngWriter w(kLinktypeRadiotap);
    const size_t start = w.bytes().size();
    w.append(0x1122334455667788ull, {0xAA, 0xBB, 0xCC, 0xDD, 0xEE}, "hello");
    const std::vector<uint8_t> got(w.bytes().begin() + static_cast<long>(start), w.bytes().end());
    const std::vector<uint8_t> expected = {
        0x06, 0x00, 0x00, 0x00, 0x38, 0x00, 0x00, 0x00,              // EPB, 56
        0x00, 0x00, 0x00, 0x00,                                      // interface 0
        0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66, 0x55,              // timestamp: upper word, then lower
        0x05, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00,              // captured, original
        0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0x00, 0x00, 0x00,              // data + zero padding
        0x01, 0x00, 0x05, 0x00, 'h', 'e', 'l', 'l', 'o', 0, 0, 0,    // opt_comment
        0x00, 0x00, 0x00, 0x00,                                      // opt_endofopt
        0x38, 0x00, 0x00, 0x00,
    };
    EXPECT_EQ(got, expected);
    EXPECT_EQ(w.recordCount(), 1u);
}

TEST(PcapngWriter, NoCommentMeansNoOptions) {
    PcapngWriter w(kLinktypeRadiotap);
    w.append(5, {1, 2, 3, 4});
    const auto bs = blocks(w.bytes());
    ASSERT_EQ(bs.size(), 3u);
    EXPECT_EQ(bs[0].type, 0x0A0D0D0Au);
    EXPECT_EQ(bs[1].type, 1u);
    EXPECT_EQ(bs[2].type, 6u);
    EXPECT_EQ(bs[2].body.size(), 24u);
    EXPECT_EQ(commentOf(bs[2].body), "");
}

// Captured length is the smaller of the packet and the snap length; the original length is kept (4.3).
TEST(PcapngWriter, PacketsAreCutAtTheSnapLength) {
    PcapngWriter w(kLinktypeRadiotap);
    w.append(1, std::vector<uint8_t>(65535, 0x11), "c");
    w.append(2, std::vector<uint8_t>(70000, 0x22), "d");
    const auto bs = blocks(w.bytes());
    ASSERT_EQ(bs.size(), 4u);
    EXPECT_EQ(rdU32(bs[2].body, 12), 65535u);
    EXPECT_EQ(rdU32(bs[2].body, 16), 65535u);
    EXPECT_EQ(rdU32(bs[3].body, 12), 65535u);
    EXPECT_EQ(rdU32(bs[3].body, 16), 70000u);
    EXPECT_EQ(commentOf(bs[3].body), "d");
}

TEST(PcapngWriter, EveryPaddingRoundTrips) {
    PcapngWriter w(kLinktypeRadiotap);
    for (size_t n = 0; n < 9; ++n)
        for (size_t c = 0; c < 9; ++c) w.append(n, std::vector<uint8_t>(n, 0x5A), std::string(c, 'x'));
    const auto bs = blocks(w.bytes());
    ASSERT_EQ(bs.size(), 2u + 81u);
    for (size_t i = 0; i < 81; ++i) {
        EXPECT_EQ(dataOf(bs[2 + i].body), std::vector<uint8_t>(i / 9, 0x5A));
        EXPECT_EQ(commentOf(bs[2 + i].body), std::string(i % 9, 'x'));
    }
}

// Labels come off the air (a drone serial, an SSID), so a comment is reduced to printable ASCII and
// its length is capped. That keeps it valid UTF-8 and free of NULs and terminal escapes.
TEST(PcapngWriter, HostileCommentIsSanitisedAndBounded) {
    PcapngWriter w(kLinktypeRadiotap);
    std::string evil("a\0b\x1b[2J\xff\xc3\x28\r\n\x7f~", 14);
    w.append(1, {0x01}, evil);
    w.append(2, {0x01}, std::string(100000, 'L'));
    const auto bs = blocks(w.bytes());
    ASSERT_EQ(bs.size(), 4u);
    EXPECT_EQ(commentOf(bs[2].body), "a?b?[2J?" "?(" "???~");
    EXPECT_EQ(commentOf(bs[3].body), std::string(PcapngWriter::kMaxCommentBytes, 'L'));
}

TEST(PcapngWriter, BufferExportsBothFormatsFromTheSameRecords) {
    CaptureBuffer b(kLinktypeBleLlPhdr);
    const Mac a{0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    b.append(1000, std::vector<uint8_t>(10, 0xAA), a);
    b.append(2000, std::vector<uint8_t>(11, 0xBB));  // no known transmitter
    const auto bs = blocks(b.exportPcapng([&](const Mac& m) { return m == a ? std::string("hit") : std::string(); }));
    ASSERT_EQ(bs.size(), 4u);
    EXPECT_EQ(rdU16(bs[1].body, 0), kLinktypeBleLlPhdr);
    EXPECT_EQ(dataOf(bs[2].body), std::vector<uint8_t>(10, 0xAA));
    EXPECT_EQ(commentOf(bs[2].body), "hit");
    EXPECT_EQ(dataOf(bs[3].body), std::vector<uint8_t>(11, 0xBB));
    EXPECT_EQ(commentOf(bs[3].body), "");
    // The classic export is untouched by the comments.
    EXPECT_EQ(b.exportPcap().size(), 24u + 16 + 10 + 16 + 11);
}

// ---- which station sent a captured frame ----

TEST(Transmitter, BleAdvertiserAddressIsLittleEndianOnAir) {
    CapturedFrame f{Band::Ble, 37, -40, 0, {0x00, 0x08, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0xDE, 0xAD}};
    const Mac want{0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    for (int type = 0; type < 16; ++type) {
        f.bytes[0] = static_cast<uint8_t>(0x40 | type);  // TxAdd set: must not matter
        const auto got = transmitterOf(f);
        const bool advA = type == 0 || type == 1 || type == 2 || type == 4 || type == 6;
        ASSERT_EQ(got.has_value(), advA) << type;
        if (advA) {
            EXPECT_EQ(*got, want) << type;
        }
    }
}

TEST(Transmitter, WifiAddr2OfManagementAndDataFrames) {
    CapturedFrame f{Band::Wifi24, 6, -40, 0, std::vector<uint8_t>(24, 0)};
    for (uint8_t i = 0; i < 6; ++i) f.bytes[10 + i] = static_cast<uint8_t>(0xA0 + i);
    const Mac want{0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5};
    f.bytes[0] = 0x80;  // Beacon
    ASSERT_TRUE(transmitterOf(f).has_value());
    EXPECT_EQ(*transmitterOf(f), want);
    f.bytes[0] = 0x08;  // Data
    ASSERT_TRUE(transmitterOf(f).has_value());
    EXPECT_EQ(*transmitterOf(f), want);
    f.bytes[0] = 0xD4;  // ACK (control: has no second address)
    EXPECT_FALSE(transmitterOf(f).has_value());
    f.bytes[0] = 0x0C;  // extension type
    EXPECT_FALSE(transmitterOf(f).has_value());
}

TEST(Transmitter, ShortFramesAreRejected) {
    for (size_t n = 0; n < 8; ++n)
        EXPECT_FALSE(transmitterOf({Band::Ble, 37, 0, 0, std::vector<uint8_t>(n, 0)}).has_value()) << n;
    for (size_t n = 0; n < 16; ++n)
        EXPECT_FALSE(transmitterOf({Band::Wifi24, 6, 0, 0, std::vector<uint8_t>(n, 0)}).has_value()) << n;
}
