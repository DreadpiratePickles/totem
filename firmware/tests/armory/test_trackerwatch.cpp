#include <gtest/gtest.h>

#include <map>
#include <vector>

#include "core/armory/detection.hpp"
#include "core/armory/submodes/trackerwatch_submode.hpp"
#include "core/armory/tracker.hpp"

using namespace totem::armory;

namespace {

struct RecSink : DetectSink {
    std::map<Mac, Detection> rows;
    int calls{0};
    void onDetection(const Detection& d) override {
        ++calls;
        rows[d.addr] = d;
    }
    void onProximity(const Proximity&) override {}
};

BleAdv withSd(uint16_t uuid, std::vector<uint8_t> bytes) {
    BleAdv a;
    a.addr = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    a.rssi = -55;
    a.serviceData.push_back(ServiceData{uuid, std::move(bytes)});
    return a;
}

// FHN service data after the 16-bit UUID: frame type, ephemeral identifier, optional hashed flags
// (Google FHN accessory spec, Tables 16/17).
std::vector<uint8_t> fhn(uint8_t frameType, size_t eidLen = 20, bool hashedFlags = true) {
    std::vector<uint8_t> b{frameType};
    b.insert(b.end(), eidLen, 0xE1);
    if (hashedFlags) b.push_back(0x55);
    return b;
}

BleAdv apple(std::vector<uint8_t> mfr) {
    BleAdv a;
    a.addr = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    a.companyId = kAppleCompanyId;
    a.mfrData = std::move(mfr);
    return a;
}

// Apple offline-finding payload after the company id, as in the OpenHaystack template:
// type 0x12, length 0x19, status, 22 key bytes, 2 key bits, hint.
std::vector<uint8_t> appleSeparated(uint8_t status = 0x10) {
    std::vector<uint8_t> b{0x12, 0x19, status};
    b.insert(b.end(), 22, 0xA5);
    b.push_back(0x03);
    b.push_back(0x00);
    return b;
}

Observation obsOf(BleAdv a, uint64_t t) { return Observation{Band::Ble, t, std::move(a)}; }

}  // namespace

// ---- matcher ----

TEST(Tracker, DultSeparatedAndNearOwner) {
    auto sep = matchTracker(withSd(kDultServiceUuid, {0xAB, 0x00}));  // flags bit0=0 -> separated
    ASSERT_TRUE(sep.has_value());
    EXPECT_EQ(sep->type, TrackerType::Dult);
    EXPECT_TRUE(sep->separated);
    auto near = matchTracker(withSd(kDultServiceUuid, {0xAB, 0x01}));  // bit0=1 -> near-owner
    ASSERT_TRUE(near.has_value());
    EXPECT_FALSE(near->separated);
}

TEST(Tracker, FmdnFrameTypes) {
    auto unwanted = matchTracker(withSd(kFmdnServiceUuid, fhn(0x41)));
    ASSERT_TRUE(unwanted.has_value());
    EXPECT_EQ(unwanted->type, TrackerType::Fmdn);
    EXPECT_TRUE(unwanted->separated);
    auto normal = matchTracker(withSd(kFmdnServiceUuid, fhn(0x40)));
    ASSERT_TRUE(normal.has_value());
    EXPECT_FALSE(normal->separated);
    EXPECT_FALSE(matchTracker(withSd(kFmdnServiceUuid, fhn(0x10))).has_value());  // other frame type
}

TEST(Tracker, AppleFindMy) {
    BleAdv a = apple(appleSeparated());
    auto m = matchTracker(a);
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(m->type, TrackerType::AppleFindMy);
    EXPECT_TRUE(m->separated);
    a.mfrData[0] = 0x10;  // wrong type byte
    EXPECT_FALSE(matchTracker(a).has_value());
}

TEST(Tracker, AppleNearbyTwoByteFormIsNotSeparated) {
    auto m = matchTracker(apple({0x12, 0x02, 0x10, 0x00}));
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(m->type, TrackerType::AppleFindMy);
    EXPECT_FALSE(m->separated);
}

// The payload length decides the state, whatever the status byte holds.
TEST(Tracker, AppleStateComesFromLengthNotAStatusBit) {
    for (int status = 0; status <= 0xFF; ++status) {
        auto sep = matchTracker(apple(appleSeparated(static_cast<uint8_t>(status))));
        ASSERT_TRUE(sep.has_value()) << status;
        EXPECT_TRUE(sep->separated) << status;
        auto near = matchTracker(apple({0x12, 0x02, static_cast<uint8_t>(status), 0x01}));
        ASSERT_TRUE(near.has_value()) << status;
        EXPECT_FALSE(near->separated) << status;
    }
}

TEST(Tracker, AppleMalformedLengthsRejected) {
    EXPECT_FALSE(matchTracker(apple({})).has_value());
    EXPECT_FALSE(matchTracker(apple({0x12})).has_value());
    EXPECT_FALSE(matchTracker(apple({0x12, 0x02})).has_value());
    EXPECT_FALSE(matchTracker(apple({0x12, 0x02, 0x00})).has_value());
    const auto full = appleSeparated();
    ASSERT_EQ(full.size(), 27u);
    for (size_t n = 0; n < full.size(); ++n)
        EXPECT_FALSE(matchTracker(apple({full.begin(), full.begin() + n})).has_value()) << "n=" << n;
    // Every declared length other than 0x02 and 0x19 is rejected, with plenty of bytes behind it.
    for (int len = 0; len <= 0xFF; ++len) {
        if (len == 0x02 || len == 0x19) continue;
        std::vector<uint8_t> b{0x12, static_cast<uint8_t>(len)};
        b.insert(b.end(), 255, 0x01);
        EXPECT_FALSE(matchTracker(apple(b)).has_value()) << "len=" << len;
    }
}

TEST(Tracker, AppleTypeFromAnotherCompanyIsNotATracker) {
    BleAdv a = apple(appleSeparated());
    a.companyId = 0x004D;
    EXPECT_FALSE(matchTracker(a).has_value());
    a.companyId.reset();
    EXPECT_FALSE(matchTracker(a).has_value());
}

// draft-ietf-dult-accessory-protocol-01 section 3.9: the near-owner bit MUST be the least
// significant bit of byte 14, the byte after the Network ID; the other 7 bits are reserved.
TEST(Tracker, DultReservedBitsIgnoredAndOnlyLsbCounts) {
    for (int flags = 0; flags <= 0xFF; ++flags) {
        auto m = matchTracker(withSd(kDultServiceUuid, {0x01, static_cast<uint8_t>(flags), 0xAA, 0xBB}));
        ASSERT_TRUE(m.has_value()) << flags;
        EXPECT_EQ(m->separated, (flags & 0x01) == 0) << flags;
    }
}

TEST(Tracker, DultNetworkIdAloneOrEmptyRejected) {
    EXPECT_FALSE(matchTracker(withSd(kDultServiceUuid, {})).has_value());
    EXPECT_FALSE(matchTracker(withSd(kDultServiceUuid, {0x01})).has_value());
}

TEST(Tracker, FmdnOnlySpecifiedLengthsAccepted) {
    for (size_t n = 0; n <= 64; ++n) {
        for (uint8_t frame : {uint8_t{0x40}, uint8_t{0x41}}) {
            std::vector<uint8_t> b(n, 0x00);
            if (n) b[0] = frame;
            const auto m = matchTracker(withSd(kFmdnServiceUuid, b));
            const bool valid = n == 21 || n == 22 || n == 33 || n == 34;
            ASSERT_EQ(m.has_value(), valid) << "n=" << n;
            if (valid) {
                EXPECT_EQ(m->separated, frame == 0x41) << "n=" << n;
            }
        }
    }
}

TEST(Tracker, MalformedServiceDataDoesNotHideALaterValidOne) {
    BleAdv a = withSd(kDultServiceUuid, {0x01});  // malformed DULT first
    a.serviceData.push_back(ServiceData{kFmdnServiceUuid, fhn(0x41)});
    auto m = matchTracker(a);
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(m->type, TrackerType::Fmdn);
    EXPECT_TRUE(m->separated);
}

TEST(Tracker, NonTrackerAdvIsNullopt) {
    EXPECT_FALSE(matchTracker(BleAdv{}).has_value());
    EXPECT_FALSE(matchTracker(withSd(0x1234, {0x00})).has_value());  // unrelated service UUID
}

// ---- submode ----

TEST(TrackerWatch, IdentityAndBand) {
    TrackerWatchSubmode m;
    EXPECT_EQ(m.id(), Submode::TrackerWatch);
    EXPECT_EQ(m.bands(), static_cast<uint8_t>(Band::Ble));
}

TEST(TrackerWatch, EmitsOnSeparatedIgnoresNearOwner) {
    TrackerWatchSubmode m;
    RecSink sink;
    m.onObservation(obsOf(withSd(kDultServiceUuid, {0xAB, 0x00}), 100), sink);  // separated
    ASSERT_EQ(sink.rows.size(), 1u);
    EXPECT_EQ(sink.rows.begin()->second.category, Category::Tracker);
    EXPECT_EQ(sink.rows.begin()->second.source, Submode::TrackerWatch);

    TrackerWatchSubmode m2;
    RecSink sink2;
    m2.onObservation(obsOf(withSd(kDultServiceUuid, {0xAB, 0x01}), 100), sink2);  // near-owner
    EXPECT_EQ(sink2.calls, 0);
}

TEST(TrackerWatch, LongitudinalAcrossGapBeyondFiveMinutes) {
    TrackerWatchSubmode m;
    RecSink sink;
    const uint64_t t0 = 1000;
    m.onObservation(obsOf(withSd(kFmdnServiceUuid, fhn(0x41)), t0), sink);
    // A 10-minute gap: the usual 5-min TTL would drop the row, but TrackerWatch keeps it, so the
    // first-seen persists -- the "it has been near me for 10 minutes" signal.
    const uint64_t t1 = t0 + 600000;
    m.tick(t1, sink);
    m.onObservation(obsOf(withSd(kFmdnServiceUuid, fhn(0x41)), t1), sink);
    ASSERT_EQ(sink.rows.size(), 1u);
    const auto& d = sink.rows.begin()->second;
    EXPECT_EQ(d.firstSeen, t0);  // not reset: longitudinal
    EXPECT_EQ(d.lastSeen, t1);
    EXPECT_EQ(d.hits, 2u);
}

TEST(Tracker, ANearOwnerElementDoesNotHideASeparatedOne) {
    BleAdv a;
    a.serviceData.push_back({kDultServiceUuid, {0x01, 0x01}});  // near owner
    std::vector<uint8_t> fhn(21, 0);
    fhn[0] = kFmdnFrameUnwantedTracking;
    a.serviceData.push_back({kFmdnServiceUuid, fhn});
    const auto m = matchTracker(a);
    ASSERT_TRUE(m.has_value());
    EXPECT_TRUE(m->separated);
    EXPECT_EQ(m->type, TrackerType::Fmdn);
}
