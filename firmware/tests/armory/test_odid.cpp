#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "core/armory/odid.hpp"

using namespace totem::armory;

namespace {

constexpr size_t kMsg = 25;

std::vector<uint8_t> basicMsg(const std::string& serial) {
    std::vector<uint8_t> m(kMsg, 0);
    m[0] = 0x00;  // type 0 = Basic ID
    // byte 1 = ID/UA type (not part of the serial); UAS-ID at bytes [2,22).
    for (size_t i = 0; i < serial.size() && i < 20; ++i) m[2 + i] = static_cast<uint8_t>(serial[i]);
    return m;
}

void putLe32(std::vector<uint8_t>& m, size_t off, int32_t v) {
    uint32_t u = static_cast<uint32_t>(v);
    m[off] = u & 0xFF;
    m[off + 1] = (u >> 8) & 0xFF;
    m[off + 2] = (u >> 16) & 0xFF;
    m[off + 3] = (u >> 24) & 0xFF;
}

std::vector<uint8_t> locMsg(int32_t lat, int32_t lon) {
    std::vector<uint8_t> m(kMsg, 0);
    m[0] = 0x10;         // type 1 = Location
    putLe32(m, 5, lat);  // lat_e7 at [5,9), lon_e7 at [9,13)
    putLe32(m, 9, lon);
    return m;
}

std::vector<uint8_t> cat(std::vector<uint8_t> a, const std::vector<uint8_t>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

std::vector<uint8_t> validPack() { return cat(basicMsg("1581F5ECCC"), locMsg(377749000, -1224194000)); }

}  // namespace

TEST(Odid, ParsesBasicIdAndLocation) {
    auto r = parseOdid(validPack());
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(r->basic.has_value());
    ASSERT_TRUE(r->loc.has_value());
    EXPECT_EQ(r->basic->serial, "1581F5ECCC");
    EXPECT_EQ(r->loc->lat_e7, 377749000);
    EXPECT_EQ(r->loc->lon_e7, -1224194000);
}

TEST(Odid, EmptyPayloadIsNullopt) { EXPECT_FALSE(parseOdid({}).has_value()); }

TEST(Odid, EveryPrefixNeverOverreads) {
    const auto full = validPack();
    ASSERT_EQ(full.size(), 50u);
    for (size_t n = 0; n <= full.size(); ++n) {
        std::vector<uint8_t> prefix(full.begin(), full.begin() + n);
        auto r = parseOdid(prefix);
        if (n < kMsg) {
            EXPECT_FALSE(r.has_value()) << "n=" << n;
        } else if (n < 2 * kMsg) {
            ASSERT_TRUE(r.has_value()) << "n=" << n;
            ASSERT_TRUE(r->basic.has_value());
            EXPECT_EQ(r->basic->serial, "1581F5ECCC");
            EXPECT_FALSE(r->loc.has_value()) << "partial location chunk must be ignored, n=" << n;
        } else {
            ASSERT_TRUE(r.has_value());
            ASSERT_TRUE(r->basic.has_value());
            ASSERT_TRUE(r->loc.has_value());
            EXPECT_EQ(r->loc->lat_e7, 377749000);
        }
    }
}

TEST(Odid, PrefixOfLocationFirstNeverOverreads) {
    const auto full = cat(locMsg(-1, 2), basicMsg("X"));
    for (size_t n = 0; n <= full.size(); ++n) {
        std::vector<uint8_t> prefix(full.begin(), full.begin() + n);
        auto r = parseOdid(prefix);
        if (n < kMsg) EXPECT_FALSE(r.has_value());
        else EXPECT_TRUE(r.has_value());
    }
}

TEST(Odid, TrailingPartialChunkIgnored) {
    auto p = cat(basicMsg("ABC"), std::vector<uint8_t>(24, 0x10));  // 24 bytes of "location" header
    auto r = parseOdid(p);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->basic->serial, "ABC");
    EXPECT_FALSE(r->loc.has_value());
}

TEST(Odid, UnknownMessageTypeSkipped) {
    std::vector<uint8_t> unknown(kMsg, 0xAA);
    unknown[0] = 0x60;  // reserved type (0xF is Message Pack)
    auto r = parseOdid(cat(unknown, basicMsg("DRONE42")));
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(r->basic.has_value());
    EXPECT_EQ(r->basic->serial, "DRONE42");
}

TEST(Odid, OnlyUnknownMessagesIsNullopt) {
    std::vector<uint8_t> unknown(kMsg, 0x00);
    unknown[0] = 0x20;
    EXPECT_FALSE(parseOdid(unknown).has_value());
}

TEST(Odid, SerialFullTwentyBytesNoNul) {
    auto r = parseOdid(basicMsg("ABCDEFGHIJKLMNOPQRST"));
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->basic->serial, "ABCDEFGHIJKLMNOPQRST");
}

TEST(Odid, SerialTrimmedAtFirstNul) {
    auto m = basicMsg("AB");
    m[2 + 5] = 'Z';  // junk after the NUL must not leak in
    auto r = parseOdid(m);
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->basic->serial, "AB");
}

TEST(Odid, LocationOnlyAndNegativeValues) {
    auto r = parseOdid(locMsg(-900000000, 1800000000));
    ASSERT_TRUE(r.has_value());
    EXPECT_FALSE(r->basic.has_value());
    ASSERT_TRUE(r->loc.has_value());
    EXPECT_EQ(r->loc->lat_e7, -900000000);
    EXPECT_EQ(r->loc->lon_e7, 1800000000);
}

TEST(Odid, GarbageDoesNotCrash) {
    // Deterministic pseudo-random garbage of many lengths.
    uint32_t s = 12345;
    for (size_t n = 0; n < 200; ++n) {
        std::vector<uint8_t> g(n);
        for (auto& b : g) {
            s = s * 1664525u + 1013904223u;
            b = static_cast<uint8_t>(s >> 24);
        }
        (void)parseOdid(g);
    }
}

// Golden: a Basic ID + Location hand-placed at the REAL opendroneid offsets (UAS-ID at byte 2, lat
// at byte 5, lon at byte 9), independent of the helper builders. Under the old (buggy) offsets this
// would misread byte 1 as the first serial char and the lat/lon four bytes early.
TEST(Odid, GoldenRealOpenDroneIdOffsets) {
    std::vector<uint8_t> basic(kMsg, 0);
    basic[0] = 0x00;  // Basic ID header
    basic[1] = 0x12;  // ID type / UA type -- NOT part of the serial
    const char* serial = "1596F3AB19";
    for (size_t i = 0; serial[i]; ++i) basic[2 + i] = static_cast<uint8_t>(serial[i]);

    std::vector<uint8_t> loc(kMsg, 0);
    loc[0] = 0x10;  // Location header
    loc[1] = 0x01;  // status (ignored)
    const uint32_t lat = static_cast<uint32_t>(377749000);
    const uint32_t lon = static_cast<uint32_t>(-1224194000);
    for (int i = 0; i < 4; ++i) {
        loc[5 + i] = (lat >> (8 * i)) & 0xFF;
        loc[9 + i] = (lon >> (8 * i)) & 0xFF;
    }

    auto r = parseOdid(cat(basic, loc));
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(r->basic.has_value());
    EXPECT_EQ(r->basic->serial, "1596F3AB19");  // byte 1 (0x12) is excluded
    ASSERT_TRUE(r->loc.has_value());
    EXPECT_EQ(r->loc->lat_e7, 377749000);
    EXPECT_EQ(r->loc->lon_e7, -1224194000);
}

TEST(Odid, ServiceDataCarrierStripsAppCodeAndCounter) {
    // Real BLE carrier: [0x0D app code][message counter][25-byte Basic ID].
    std::vector<uint8_t> sd = {0x0D, 0x42};
    const auto msg = basicMsg("DRONE0001");
    sd.insert(sd.end(), msg.begin(), msg.end());
    auto r = parseOdidServiceData(sd);
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(r->basic.has_value());
    EXPECT_EQ(r->basic->serial, "DRONE0001");
}

TEST(Odid, ServiceDataWrongAppCodeOrShortIsNullopt) {
    std::vector<uint8_t> sd = {0xFF, 0x00};  // wrong app code
    const auto msg = basicMsg("X");
    sd.insert(sd.end(), msg.begin(), msg.end());
    EXPECT_FALSE(parseOdidServiceData(sd).has_value());
    EXPECT_FALSE(parseOdidServiceData({0x0D}).has_value());  // too short
    EXPECT_FALSE(parseOdidServiceData({}).has_value());
}

// ---- Message Pack (type 0xF): [header][single message size = 25][count][count * 25 bytes] ----

namespace {
std::vector<uint8_t> packOf(const std::vector<std::vector<uint8_t>>& msgs) {
    std::vector<uint8_t> p{0xF2, 25, static_cast<uint8_t>(msgs.size())};
    for (const auto& m : msgs) p.insert(p.end(), m.begin(), m.end());
    return p;
}
std::vector<uint8_t> typed(uint8_t type) {
    std::vector<uint8_t> m(kMsg, 0);
    m[0] = static_cast<uint8_t>(type << 4);
    return m;
}
}  // namespace

TEST(OdidPack, BasicIdAndLocation) {
    auto r = parseOdid(packOf({basicMsg("1581F5PACK"), locMsg(377749000, -1224194000)}));
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(r->basic.has_value());
    ASSERT_TRUE(r->loc.has_value());
    EXPECT_EQ(r->basic->serial, "1581F5PACK");
    EXPECT_EQ(r->loc->lat_e7, 377749000);
    EXPECT_EQ(r->loc->lon_e7, -1224194000);
}

TEST(OdidPack, Ble5ServiceDataCarrier) {
    std::vector<uint8_t> sd{0x0D, 0x07};
    const auto p = packOf({locMsg(1, 2), basicMsg("BLE5PACK")});
    sd.insert(sd.end(), p.begin(), p.end());
    auto r = parseOdidServiceData(sd);
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(r->basic.has_value());
    EXPECT_EQ(r->basic->serial, "BLE5PACK");
}

TEST(OdidPack, NineMessagesAcceptedTenRejected) {
    std::vector<std::vector<uint8_t>> msgs(8, typed(2));  // Authentication pages
    msgs.push_back(basicMsg("NINTH"));
    auto r = parseOdid(packOf(msgs));
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(r->basic.has_value());
    EXPECT_EQ(r->basic->serial, "NINTH");
    msgs.push_back(basicMsg("TENTH"));
    EXPECT_FALSE(parseOdid(packOf(msgs)).has_value());
}

TEST(OdidPack, EveryOtherCountRejected) {
    auto p = packOf({basicMsg("A"), locMsg(1, 2)});
    p.resize(3 + 255 * kMsg, 0);  // enough bytes behind it for any count
    for (int count = 0; count <= 255; ++count) {
        p[2] = static_cast<uint8_t>(count);
        EXPECT_EQ(parseOdid(p).has_value(), count >= 1 && count <= 9) << count;
    }
}

TEST(OdidPack, WrongSingleMessageSizeRejected) {
    for (int size = 0; size <= 255; ++size) {
        auto p = packOf({basicMsg("A"), locMsg(1, 2)});
        p[1] = static_cast<uint8_t>(size);
        EXPECT_EQ(parseOdid(p).has_value(), size == 25) << size;
    }
}

TEST(OdidPack, EveryTruncationRejected) {
    const auto p = packOf({basicMsg("A"), locMsg(1, 2), typed(4)});
    ASSERT_EQ(p.size(), 78u);
    for (size_t n = 0; n < p.size(); ++n)
        EXPECT_FALSE(parseOdid({p.begin(), p.begin() + n}).has_value()) << "n=" << n;
    EXPECT_TRUE(parseOdid(p).has_value());
}

TEST(OdidPack, NestedPackRejectedWhole) {
    EXPECT_FALSE(parseOdid(packOf({basicMsg("A"), typed(0xF)})).has_value());
    auto nested = typed(0xF);
    nested[1] = 25;
    nested[2] = 1;
    EXPECT_FALSE(parseOdid(packOf({basicMsg("A"), nested})).has_value());
}

TEST(OdidPack, ReservedInnerTypeRejectedWhole) {
    for (int t = 0; t <= 0xF; ++t)
        EXPECT_EQ(parseOdid(packOf({basicMsg("A"), typed(static_cast<uint8_t>(t))})).has_value(), t <= 5) << t;
}

TEST(OdidPack, TrailingBytesAfterThePackIgnored) {
    auto p = packOf({basicMsg("PACKED")});
    const auto extra = locMsg(5, 6);
    p.insert(p.end(), extra.begin(), extra.end());
    auto r = parseOdid(p);
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(r->basic.has_value());
    EXPECT_EQ(r->basic->serial, "PACKED");
    EXPECT_FALSE(r->loc.has_value());
}

// A pack is only valid as the whole payload. After a plain message its bytes are not read as
// misaligned messages.
TEST(OdidPack, PackAfterAPlainMessageStopsParsing) {
    auto p = basicMsg("FIRST");
    const auto pk = packOf({locMsg(1, 2)});
    p.insert(p.end(), pk.begin(), pk.end());
    p.resize(p.size() + 100, 0x10);  // would read as Location messages if parsing ran on
    auto r = parseOdid(p);
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(r->basic.has_value());
    EXPECT_EQ(r->basic->serial, "FIRST");
    EXPECT_FALSE(r->loc.has_value());
}

TEST(OdidPack, GarbageBehindAPackHeaderDoesNotCrash) {
    uint32_t s = 99;
    for (size_t n = 0; n < 300; ++n) {
        std::vector<uint8_t> g(n);
        for (auto& b : g) {
            s = s * 1664525u + 1013904223u;
            b = static_cast<uint8_t>(s >> 24);
        }
        if (n > 0) g[0] = 0xF0;
        if (n > 1) g[1] = 25;
        if (n > 2) g[2] = static_cast<uint8_t>(n % 12);
        (void)parseOdid(g);
        (void)parseOdidWifiVendorIe(g);
    }
}

// Wi-Fi Beacon carrier (opendroneid-core-c wifi.c): vendor IE body = OUI FA-0B-BC, type 0x0D,
// message counter, Message Pack.
TEST(OdidPack, WifiVendorIeCarrier) {
    std::vector<uint8_t> ie{0xFA, 0x0B, 0xBC, 0x0D, 0x33};
    const auto p = packOf({basicMsg("WIFIPACK"), locMsg(1, 2)});
    ie.insert(ie.end(), p.begin(), p.end());
    auto r = parseOdidWifiVendorIe(ie);
    ASSERT_TRUE(r.has_value());
    ASSERT_TRUE(r->basic.has_value());
    EXPECT_EQ(r->basic->serial, "WIFIPACK");
    for (size_t i = 0; i < 4; ++i) {  // wrong OUI or type
        auto bad = ie;
        bad[i] = static_cast<uint8_t>(bad[i] ^ 0xFF);
        EXPECT_FALSE(parseOdidWifiVendorIe(bad).has_value()) << i;
    }
    for (size_t n = 0; n < ie.size(); ++n)
        EXPECT_FALSE(parseOdidWifiVendorIe({ie.begin(), ie.begin() + n}).has_value()) << n;
}
