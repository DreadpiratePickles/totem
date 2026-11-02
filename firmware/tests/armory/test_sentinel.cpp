#include <gtest/gtest.h>

#include <vector>

#include "core/armory/closeness.hpp"
#include "core/armory/detection.hpp"
#include "core/armory/signature_db.hpp"
#include "core/armory/submodes/sentinel_submode.hpp"

using namespace totem::armory;

namespace {

struct RecSink : DetectSink {
    std::vector<Detection> detections;
    std::vector<Proximity> proximities;
    void onDetection(const Detection& d) override { detections.push_back(d); }
    void onProximity(const Proximity& p) override { proximities.push_back(p); }
};

constexpr Mac kAxonMac{0x00, 0x25, 0xDF, 0x01, 0x02, 0x03};
constexpr Mac kDjiMac{0x60, 0x60, 0x1F, 0xAA, 0xBB, 0xCC};
constexpr Mac kOther{0x02, 0x11, 0x22, 0x33, 0x44, 0x55};

Observation bleObs(BleAdv adv, uint64_t t = 100) { return Observation{Band::Ble, t, std::move(adv)}; }

}  // namespace

TEST(Sentinel, Metadata) {
    auto db = SignatureDb::seeded();
    SentinelSubmode s(db);
    EXPECT_EQ(s.id(), Submode::Sentinel);
    EXPECT_EQ(s.bands(), static_cast<uint8_t>(Band::Ble));
}

TEST(Sentinel, AxonAdvEmitsDetectionAndProximity) {
    auto db = SignatureDb::seeded();
    SentinelSubmode s(db);
    RecSink sink;
    BleAdv adv;
    adv.addr = kOther;
    adv.rssi = -60;
    adv.companyId = 0x034D;
    s.onObservation(bleObs(adv), sink);

    ASSERT_EQ(sink.detections.size(), 1u);
    EXPECT_EQ(sink.detections[0].category, Category::Bodycam);
    EXPECT_EQ(sink.detections[0].source, Submode::Sentinel);
    EXPECT_EQ(sink.detections[0].label, "Axon");
    ASSERT_EQ(sink.proximities.size(), 1u);
    EXPECT_EQ(sink.proximities[0].source, Submode::Sentinel);
    EXPECT_EQ(sink.proximities[0].addr, kOther);
    EXPECT_EQ(sink.proximities[0].rssi, -60);
    EXPECT_EQ(sink.proximities[0].closeness, rssiToCloseness(-60));
}

TEST(Sentinel, AxonServiceUuidAndOuiAlsoMatch) {
    auto db = SignatureDb::seeded();
    SentinelSubmode s(db);
    RecSink sink;
    BleAdv a;
    a.addr = kOther;
    a.rssi = -70;
    a.serviceUuids = {0xFC81};
    s.onObservation(bleObs(a), sink);
    BleAdv b;
    b.addr = kAxonMac;
    b.rssi = -50;
    s.onObservation(bleObs(b), sink);
    EXPECT_EQ(sink.detections.size(), 2u);
    EXPECT_EQ(sink.proximities.size(), 2u);
}

TEST(Sentinel, NonAxonMatchEmitsNothing) {
    auto db = SignatureDb::seeded();
    SentinelSubmode s(db);
    RecSink sink;
    BleAdv adv;
    adv.addr = kDjiMac;  // DJI drone OUI: matches the DB but is not Axon
    adv.rssi = -50;
    s.onObservation(bleObs(adv), sink);
    EXPECT_TRUE(sink.detections.empty());
    EXPECT_TRUE(sink.proximities.empty());
}

TEST(Sentinel, UnmatchedAdvEmitsNothing) {
    auto db = SignatureDb::seeded();
    SentinelSubmode s(db);
    RecSink sink;
    BleAdv adv;
    adv.addr = kOther;
    adv.rssi = -50;
    s.onObservation(bleObs(adv), sink);
    EXPECT_TRUE(sink.detections.empty());
    EXPECT_TRUE(sink.proximities.empty());
}

TEST(Sentinel, NonBleObservationIgnored) {
    auto db = SignatureDb::seeded();
    SentinelSubmode s(db);
    RecSink sink;
    WifiFrame f;
    f.addr2 = kAxonMac;
    s.onObservation(Observation{Band::Wifi24, 100, f}, sink);
    EXPECT_TRUE(sink.detections.empty());
    EXPECT_TRUE(sink.proximities.empty());
}

TEST(Sentinel, RepeatUpsertsDetectionAndEmitsEveryProximity) {
    auto db = SignatureDb::seeded();
    SentinelSubmode s(db);
    RecSink sink;
    BleAdv adv;
    adv.addr = kAxonMac;
    adv.rssi = -80;
    s.onObservation(bleObs(adv, 100), sink);
    adv.rssi = -45;
    s.onObservation(bleObs(adv, 200), sink);
    ASSERT_EQ(sink.detections.size(), 2u);  // upsert emits the updated row each time
    EXPECT_EQ(sink.detections[1].hits, 2u);
    EXPECT_EQ(sink.detections[1].firstSeen, 100u);
    EXPECT_EQ(sink.detections[1].lastSeen, 200u);
    ASSERT_EQ(sink.proximities.size(), 2u);
    EXPECT_GT(sink.proximities[1].closeness, sink.proximities[0].closeness);
}
