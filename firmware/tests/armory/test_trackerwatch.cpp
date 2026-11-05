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
    auto unwanted = matchTracker(withSd(kFmdnServiceUuid, {0x41, 0x00}));
    ASSERT_TRUE(unwanted.has_value());
    EXPECT_EQ(unwanted->type, TrackerType::Fmdn);
    EXPECT_TRUE(unwanted->separated);
    auto normal = matchTracker(withSd(kFmdnServiceUuid, {0x40, 0x00}));
    ASSERT_TRUE(normal.has_value());
    EXPECT_FALSE(normal->separated);
    EXPECT_FALSE(matchTracker(withSd(kFmdnServiceUuid, {0x10})).has_value());  // other frame type
}

TEST(Tracker, AppleFindMy) {
    BleAdv a;
    a.companyId = kAppleCompanyId;
    a.mfrData = {kAppleFindMyType, 0x01};  // type 0x12, status bit0 = separated
    auto m = matchTracker(a);
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(m->type, TrackerType::AppleFindMy);
    EXPECT_TRUE(m->separated);
    a.mfrData = {0x10, 0x01};  // wrong type byte
    EXPECT_FALSE(matchTracker(a).has_value());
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
    m.onObservation(obsOf(withSd(kFmdnServiceUuid, {0x41}), t0), sink);
    // A 10-minute gap: the usual 5-min TTL would drop the row, but TrackerWatch keeps it, so the
    // first-seen persists -- the "it has been near me for 10 minutes" signal.
    const uint64_t t1 = t0 + 600000;
    m.tick(t1, sink);
    m.onObservation(obsOf(withSd(kFmdnServiceUuid, {0x41}), t1), sink);
    ASSERT_EQ(sink.rows.size(), 1u);
    const auto& d = sink.rows.begin()->second;
    EXPECT_EQ(d.firstSeen, t0);  // not reset: longitudinal
    EXPECT_EQ(d.lastSeen, t1);
    EXPECT_EQ(d.hits, 2u);
}
