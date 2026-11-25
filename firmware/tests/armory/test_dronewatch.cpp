#include <gtest/gtest.h>

#include <map>

#include "core/armory/detection.hpp"
#include "core/armory/odid.hpp"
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
    p[0] = 0x00;  // Basic ID; byte 1 = ID/UA type; UAS-ID at [2,22)
    for (size_t i = 0; i < serial.size() && i < 20; ++i) p[2 + i] = static_cast<uint8_t>(serial[i]);
    if (withLoc) {
        std::vector<uint8_t> l(25, 0);
        l[0] = 0x10;  // Location; lat at [5,9), lon at [9,13)
        const int32_t lat = 377749000, lon = -1224194000;
        for (int i = 0; i < 4; ++i) {
            l[5 + i] = (static_cast<uint32_t>(lat) >> (8 * i)) & 0xFF;
            l[9 + i] = (static_cast<uint32_t>(lon) >> (8 * i)) & 0xFF;
        }
        p.insert(p.end(), l.begin(), l.end());
    }
    return p;
}

// Wrap ODID messages in the real BLE Service-Data AD payload: [0x0D app code][counter][messages].
std::vector<uint8_t> odidSd(std::vector<uint8_t> messages) {
    std::vector<uint8_t> sd = {0x0D, 0x01};
    sd.insert(sd.end(), messages.begin(), messages.end());
    return sd;
}

Observation bleObs(std::vector<uint8_t> messages, uint64_t t = 100) {
    BleAdv a;
    a.addr = kDrone;
    a.rssi = -60;
    a.serviceData.push_back(ServiceData{kOdidBleServiceUuid, odidSd(std::move(messages))});
    return Observation{Band::Ble, t, a};
}

Observation wifiRaw(std::vector<uint8_t> ie, uint64_t t = 100) {
    WifiFrame f;
    f.addr2 = kDrone;
    f.rssi = -50;
    f.channel = 6;
    f.type = WifiType::Beacon;
    f.vendorIe = std::move(ie);
    return Observation{Band::Wifi24, t, f};
}

// Wrap ODID messages in the Beacon vendor IE: OUI FA-0B-BC, type 0x0D, message counter.
Observation wifiObs(const std::vector<uint8_t>& messages, uint64_t t = 100) {
    std::vector<uint8_t> ie{0xFA, 0x0B, 0xBC, 0x0D, 0x01};
    ie.insert(ie.end(), messages.begin(), messages.end());
    return wifiRaw(std::move(ie), t);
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

TEST(DroneWatch, GarbageServiceDataNoDetection) {
    DroneWatchSubmode m;
    RecSink sink;
    m.onObservation(bleObs({0x4C, 0x00, 0x12, 0x19, 0x00}), sink);  // short garbage in 0xFFFA
    m.onObservation(bleObs(std::vector<uint8_t>(25, 0xFF)), sink);  // unknown message type
    m.onObservation(bleObs({}), sink);                             // empty
    m.onObservation(wifiRaw({0xDD, 0x05}), sink);
    // A BLE adv with no ODID service data at all is also ignored.
    BleAdv bare;
    bare.addr = kDrone;
    m.onObservation(Observation{Band::Ble, 100, bare}, sink);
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

// Real carriers: BLE 5 service data and the Wi-Fi Beacon vendor IE both carry a Message Pack.
TEST(DroneWatch, MessagePackFromBleAndWifi) {
    std::vector<uint8_t> msgPack{0xF2, 25, 2};
    const auto two = pack("PACKED01", true);
    msgPack.insert(msgPack.end(), two.begin(), two.end());

    DroneWatchSubmode ble;
    RecSink s1;
    ble.onObservation(bleObs(msgPack), s1);
    ASSERT_EQ(s1.rows.size(), 1u);
    EXPECT_EQ(s1.rows.at(kDrone).label, "PACKED01 @377749000,-1224194000");

    DroneWatchSubmode wifi;
    RecSink s2;
    wifi.onObservation(wifiObs(msgPack), s2);
    ASSERT_EQ(s2.rows.size(), 1u);
    EXPECT_EQ(s2.rows.at(kDrone).label, "PACKED01 @377749000,-1224194000");
}

// The Remote ID IE need not be the first vendor IE in the beacon.
TEST(DroneWatch, WifiRemoteIdInALaterVendorIe) {
    std::vector<uint8_t> ie{0xFA, 0x0B, 0xBC, 0x0D, 0x01, 0xF2, 25, 1};
    const auto one = pack("LATERIE", false);
    ie.insert(ie.end(), one.begin(), one.end());

    Observation o = wifiRaw({0x00, 0x50, 0xF2, 0x02, 0x01});  // first vendor IE is something else
    auto& f = std::get<WifiFrame>(o.data);
    f.ies.push_back(InfoElement{0, {'s', 's', 'i', 'd'}});
    f.ies.push_back(InfoElement{221, {0x00, 0x50, 0xF2, 0x02, 0x01}});
    f.ies.push_back(InfoElement{221, ie});
    DroneWatchSubmode m;
    RecSink sink;
    m.onObservation(o, sink);
    ASSERT_EQ(sink.rows.size(), 1u);
    EXPECT_EQ(sink.rows.at(kDrone).label, "LATERIE");

    // The same bytes under another element id are not a vendor IE.
    std::get<WifiFrame>(o.data).ies.back().tagId = 220;
    DroneWatchSubmode m2;
    RecSink sink2;
    m2.onObservation(o, sink2);
    EXPECT_EQ(sink2.detectionCalls, 0);
}

TEST(DroneWatch, HostilePackNoDetection) {
    std::vector<uint8_t> p{0xF2, 25, 10};  // count above the standard maximum of 9
    for (int i = 0; i < 10; ++i) {
        const auto one = pack("EVIL", false);
        p.insert(p.end(), one.begin(), one.end());
    }
    DroneWatchSubmode m;
    RecSink sink;
    m.onObservation(bleObs(p), sink);
    m.onObservation(wifiObs(p), sink);
    EXPECT_EQ(sink.detectionCalls, 0);
}

// Another vendor's IE is not a Remote ID, even when its first bytes look like a Basic ID message.
TEST(DroneWatch, OtherVendorIeIsNotADrone) {
    std::vector<uint8_t> wps{0x00, 0x50, 0xF2, 0x04};
    wps.resize(60, 0x41);
    DroneWatchSubmode m;
    RecSink sink;
    m.onObservation(wifiRaw(wps), sink);
    EXPECT_EQ(sink.detectionCalls, 0);
}
