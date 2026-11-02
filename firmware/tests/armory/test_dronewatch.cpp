#include <gtest/gtest.h>

#include <map>

#include "core/armory/detection.hpp"
#include "core/armory/submode.hpp"
#include "core/armory/submodes/dronewatch_submode.hpp"

using namespace totem::armory;

namespace {

struct RecSink : DetectSink {
    std::map<Mac, Detection> rows;
    int detectionCalls{0};
    void onDetection(const Detection& d) override {
        ++detectionCalls;
        rows[d.addr] = d;
    }
    void onProximity(const Proximity&) override {}
};

constexpr Mac kDrone{0x60, 0x60, 0x1F, 0x01, 0x02, 0x03};

std::vector<uint8_t> pack(const std::string& serial, bool withLoc) {
    std::vector<uint8_t> p(25, 0);
    p[0] = 0x00;
    for (size_t i = 0; i < serial.size() && i < 20; ++i) p[1 + i] = static_cast<uint8_t>(serial[i]);
    if (withLoc) {
        std::vector<uint8_t> l(25, 0);
        l[0] = 0x10;
        const int32_t lat = 377749000, lon = -1224194000;
        for (int i = 0; i < 4; ++i) {
            l[1 + i] = (static_cast<uint32_t>(lat) >> (8 * i)) & 0xFF;
            l[5 + i] = (static_cast<uint32_t>(lon) >> (8 * i)) & 0xFF;
        }
        p.insert(p.end(), l.begin(), l.end());
    }
    return p;
}

Observation bleObs(std::vector<uint8_t> mfr, uint64_t t = 100) {
    BleAdv a;
    a.addr = kDrone;
    a.rssi = -60;
    a.mfrData = std::move(mfr);
    return Observation{Band::Ble, t, a};
}

Observation wifiObs(std::vector<uint8_t> ie, uint64_t t = 100) {
    WifiFrame f;
    f.addr2 = kDrone;
    f.rssi = -50;
    f.channel = 6;
    f.type = WifiType::Beacon;
    f.vendorIe = std::move(ie);
    return Observation{Band::Wifi24, t, f};
}

}  // namespace

TEST(DroneWatch, IdentityAndBands) {
    DroneWatchSubmode m;
    EXPECT_EQ(m.id(), Submode::DroneWatch);
    EXPECT_EQ(m.bands(), static_cast<uint8_t>(Band::Ble) | static_cast<uint8_t>(Band::Wifi24));
}

TEST(DroneWatch, EmitsDetectionFromBleAndWifi) {
    DroneWatchSubmode m;
    RecSink sink;

    m.onObservation(bleObs(pack("1581F5ECCC", false)), sink);
    ASSERT_EQ(sink.rows.size(), 1u);
    const auto& d = sink.rows.at(kDrone);
    EXPECT_EQ(d.category, Category::Drone);
    EXPECT_EQ(d.source, Submode::DroneWatch);
    EXPECT_EQ(d.band, Band::Ble);
    EXPECT_NE(d.label.find("1581F5ECCC"), std::string::npos);

    DroneWatchSubmode m2;
    RecSink sink2;
    m2.onObservation(wifiObs(pack("WIFIDRONE1", false)), sink2);
    ASSERT_EQ(sink2.rows.size(), 1u);
    const auto& w = sink2.rows.at(kDrone);
    EXPECT_EQ(w.category, Category::Drone);
    EXPECT_EQ(w.band, Band::Wifi24);
    EXPECT_NE(w.label.find("WIFIDRONE1"), std::string::npos);
}

TEST(DroneWatch, GarbageMfrDataNoDetection) {
    DroneWatchSubmode m;
    RecSink sink;
    m.onObservation(bleObs({0x4C, 0x00, 0x12, 0x19, 0x00}), sink);  // short garbage
    m.onObservation(bleObs(std::vector<uint8_t>(25, 0xFF)), sink);  // unknown type
    m.onObservation(bleObs({}), sink);
    m.onObservation(wifiObs({0xDD, 0x05}), sink);
    EXPECT_EQ(sink.detectionCalls, 0);
}

TEST(DroneWatch, LocationAppendedToLabel) {
    DroneWatchSubmode m;
    RecSink sink;
    m.onObservation(bleObs(pack("SN1", true)), sink);
    ASSERT_EQ(sink.rows.size(), 1u);
    EXPECT_EQ(sink.rows.at(kDrone).label, "SN1 @377749000,-1224194000");
}

TEST(DroneWatch, LocationOnlyMessageNoDetection) {
    DroneWatchSubmode m;
    RecSink sink;
    auto p = pack("X", true);
    p.erase(p.begin(), p.begin() + 25);  // drop Basic ID, keep Location
    m.onObservation(bleObs(p), sink);
    EXPECT_EQ(sink.detectionCalls, 0);
}

TEST(DroneWatch, DedupesPerAddrAndBumpsHits) {
    DroneWatchSubmode m;
    RecSink sink;
    m.onObservation(bleObs(pack("SN1", false), 100), sink);
    m.onObservation(bleObs(pack("SN1", false), 200), sink);
    ASSERT_EQ(sink.rows.size(), 1u);
    EXPECT_EQ(sink.rows.at(kDrone).hits, 2u);
    EXPECT_EQ(sink.rows.at(kDrone).firstSeen, 100u);
    EXPECT_EQ(sink.rows.at(kDrone).lastSeen, 200u);
}
