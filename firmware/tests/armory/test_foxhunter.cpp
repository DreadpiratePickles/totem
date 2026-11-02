#include <gtest/gtest.h>

#include <vector>

#include "core/armory/closeness.hpp"
#include "core/armory/submodes/foxhunter_submode.hpp"

using namespace totem::armory;

namespace {

struct RecSink : DetectSink {
    std::vector<Proximity> prox;
    int detectionCalls{0};
    void onDetection(const Detection&) override { ++detectionCalls; }
    void onProximity(const Proximity& p) override { prox.push_back(p); }
};

constexpr Mac kTarget{0xAA, 0xBB, 0xCC, 0x01, 0x02, 0x03};
constexpr Mac kOther{0x02, 0x11, 0x22, 0x33, 0x44, 0x55};

Observation bleObs(const Mac& addr, int8_t rssi, uint64_t t = 100) {
    BleAdv a;
    a.addr = addr;
    a.rssi = rssi;
    return Observation{Band::Ble, t, a};
}

}  // namespace

TEST(Foxhunter, LockedTargetEmitsProximityRssiToCloseness) {
    FoxhunterSubmode fh;
    RecSink sink;
    fh.lock(kTarget);
    EXPECT_TRUE(fh.locked());
    fh.onObservation(bleObs(kTarget, -90), sink);
    fh.onObservation(bleObs(kTarget, -50), sink);
    ASSERT_EQ(sink.prox.size(), 2u);
    EXPECT_GT(sink.prox[1].closeness, sink.prox[0].closeness);
    for (const auto& p : sink.prox) {
        EXPECT_EQ(p.source, Submode::Foxhunter);
        EXPECT_EQ(p.addr, kTarget);
    }
    EXPECT_EQ(sink.prox[0].rssi, -90);
    EXPECT_EQ(sink.prox[1].rssi, -50);

    fh.onObservation(bleObs(kOther, -40), sink);
    EXPECT_EQ(sink.prox.size(), 2u);
    EXPECT_EQ(sink.detectionCalls, 0);
}

TEST(Foxhunter, NoLockNoOutput) {
    FoxhunterSubmode fh;
    RecSink sink;
    EXPECT_FALSE(fh.locked());
    fh.onObservation(bleObs(kTarget, -50), sink);
    EXPECT_TRUE(sink.prox.empty());
    EXPECT_EQ(sink.detectionCalls, 0);
}

TEST(Foxhunter, ClampsAtBothEnds) {
    FoxhunterSubmode fh;
    RecSink sink;
    fh.lock(kTarget);
    fh.onObservation(bleObs(kTarget, -120), sink);
    fh.onObservation(bleObs(kTarget, -10), sink);
    ASSERT_EQ(sink.prox.size(), 2u);
    EXPECT_EQ(sink.prox[0].closeness, 0);
    EXPECT_EQ(sink.prox[1].closeness, 255);
}

TEST(Foxhunter, MappingIsMonotonicAndHitsEndpoints) {
    EXPECT_EQ(rssiToCloseness(-100), 0);
    EXPECT_EQ(rssiToCloseness(-40), 255);
    EXPECT_EQ(rssiToCloseness(-70), 128);  // round(30*255/60) = 127.5 -> 128
    for (int r = -128; r < 0; ++r) EXPECT_LE(rssiToCloseness(r), rssiToCloseness(r + 1)) << r;
}

TEST(Foxhunter, IgnoresWifiAndUnlockSilences) {
    FoxhunterSubmode fh;
    RecSink sink;
    fh.lock(kTarget);
    WifiFrame f;
    f.addr2 = kTarget;
    f.rssi = -50;
    fh.onObservation(Observation{Band::Wifi24, 1, f}, sink);
    EXPECT_TRUE(sink.prox.empty());
    fh.unlock();
    fh.onObservation(bleObs(kTarget, -50), sink);
    EXPECT_TRUE(sink.prox.empty());
}
