#include <gtest/gtest.h>

#include "core/mesh/wire.hpp"

TEST(Wire, RoundTripTextFrame) {
    totem::mesh::Frame f{1, totem::mesh::FrameType::Text, 7, {{1,1,1,1,1,1}}, {{2,2,2,2,2,2}}, 123, "hello"};
    auto bytes = totem::mesh::encode(f);
    ASSERT_FALSE(bytes.empty());
    auto g = totem::mesh::decode(bytes);
    ASSERT_TRUE(g.has_value());
    EXPECT_EQ(g->id, 7u); EXPECT_EQ(g->body, "hello"); EXPECT_EQ(g->to, f.to);
}

TEST(Wire, OverLongBodyRejectedAndMalformedDecodes) {
    totem::mesh::Frame f{1, totem::mesh::FrameType::Text, 1, {}, {}, 0, std::string(181,'x')};
    EXPECT_TRUE(totem::mesh::encode(f).empty());        // > kMaxBody
    EXPECT_FALSE(totem::mesh::decode({0x01}).has_value());            // short
    EXPECT_FALSE(totem::mesh::decode(std::vector<uint8_t>(40,0xFF)).has_value()); // bad version/len
}

TEST(Wire, ByteLayoutIsLittleEndianAndFixed) {
    using namespace totem::mesh;
    Frame f{1, FrameType::Ack, 0x0102030405060708ULL, {{0xA1,0xA2,0xA3,0xA4,0xA5,0xA6}},
            {{0xB1,0xB2,0xB3,0xB4,0xB5,0xB6}}, 0x1112131415161718ULL, "ab"};
    const std::vector<uint8_t> expect = {
        0x01, 0x01,
        0x08,0x07,0x06,0x05,0x04,0x03,0x02,0x01,
        0xA1,0xA2,0xA3,0xA4,0xA5,0xA6,
        0xB1,0xB2,0xB3,0xB4,0xB5,0xB6,
        0x18,0x17,0x16,0x15,0x14,0x13,0x12,0x11,
        0x02,0x00,
        'a','b'};
    EXPECT_EQ(encode(f), expect);
    auto g = decode(expect);
    ASSERT_TRUE(g.has_value());
    EXPECT_EQ(g->type, FrameType::Ack);
    EXPECT_EQ(g->id, 0x0102030405060708ULL);
    EXPECT_EQ(g->ts, 0x1112131415161718ULL);
    EXPECT_EQ(g->from, f.from);
    EXPECT_EQ(g->body, "ab");
}

TEST(Wire, MaxBodyRoundTripsAndEmptyBodyOk) {
    using namespace totem::mesh;
    Frame f{kCurrentVersion, FrameType::Text, 5, {}, {}, 9, std::string(kMaxBody, 'z')};
    auto g = decode(encode(f));
    ASSERT_TRUE(g.has_value());
    EXPECT_EQ(g->body.size(), kMaxBody);
    Frame a{kCurrentVersion, FrameType::Ack, 5, {}, {}, 9, ""};
    auto h = decode(encode(a));
    ASSERT_TRUE(h.has_value());
    EXPECT_TRUE(h->body.empty());
}

TEST(Wire, DecodeRejectsEveryMalformedShape) {
    using namespace totem::mesh;
    Frame f{kCurrentVersion, FrameType::Text, 5, {}, {}, 9, "hello"};
    const auto good = encode(f);
    ASSERT_TRUE(decode(good).has_value());

    // Every strict prefix is rejected (header truncation and body truncation).
    for (size_t n = 0; n < good.size(); ++n) {
        std::vector<uint8_t> p(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n));
        EXPECT_FALSE(decode(p).has_value()) << "prefix " << n;
    }
    auto bad = good; bad[0] = 2;  EXPECT_FALSE(decode(bad).has_value());   // version
    bad = good;      bad[0] = 0;  EXPECT_FALSE(decode(bad).has_value());   // version
    bad = good;      bad[1] = 2;  EXPECT_FALSE(decode(bad).has_value());   // type
    bad = good;      bad[30] = 0xFF; bad[31] = 0xFF;                       // len 65535 > remaining
    EXPECT_FALSE(decode(bad).has_value());
    bad = good;      bad[30] = 6;                                          // len 6 > remaining 5
    EXPECT_FALSE(decode(bad).has_value());
    EXPECT_FALSE(decode({}).has_value());
}
