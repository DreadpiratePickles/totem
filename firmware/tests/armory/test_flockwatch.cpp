#include <gtest/gtest.h>

#include <map>

#include "core/armory/detection.hpp"
#include "core/armory/signature_db.hpp"
#include "core/armory/submode.hpp"
#include "core/armory/submodes/flockwatch_submode.hpp"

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

constexpr Mac kFlockMac{0xB4, 0x1E, 0x52, 0x01, 0x02, 0x03};  // synthetic Flock OUI for tests
constexpr Mac kOther{0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
constexpr Mac kBroadcast{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

std::vector<uint8_t> bytes(const std::string& s) { return {s.begin(), s.end()}; }

Observation wifiObs(const Mac& tx, WifiType type, std::vector<uint8_t> ssid, uint64_t t = 100,
                    int8_t rssi = -55, const Mac& rx = kBroadcast) {
    WifiFrame f;
    f.addr1 = rx;
    f.addr2 = tx;
    f.rssi = rssi;
    f.channel = 6;
    f.type = type;
    f.ssid = std::move(ssid);
    return Observation{Band::Wifi24, t, f};
}

// The seeded Flock entry is name-only (no OUI), so build a DB with a Flock OUI to exercise
// the OUI path.
SignatureDb flockOuiDb() {
    SignatureDb db;
    Signature s;
    s.vendor = "Flock Safety";
    s.category = Category::Camera;
    s.ouiPrefixes = {{0xB4, 0x1E, 0x52}};
    db.add(std::move(s));
    return db;
}

}  // namespace

TEST(FlockWatch, MatchesFlockByAddrOui) {
    SignatureDb db = flockOuiDb();
    FlockWatchSubmode sm(db);
    EXPECT_EQ(sm.id(), Submode::FlockWatch);
    EXPECT_EQ(sm.bands(), static_cast<uint8_t>(Band::Wifi24));

    RecSink sink;
    sm.onObservation(wifiObs(kFlockMac, WifiType::Beacon, bytes("anything"), 100), sink);
    ASSERT_EQ(sink.rows.size(), 1u);
    const Detection& d = sink.rows.at(kFlockMac);
    EXPECT_EQ(d.category, Category::Camera);
    EXPECT_EQ(d.label, "Flock Safety");
    EXPECT_EQ(d.confidence, Confidence::Likely);  // OUI vendor match: strong but spoofable
    EXPECT_EQ(d.source, Submode::FlockWatch);
    EXPECT_EQ(d.band, Band::Wifi24);
    EXPECT_EQ(d.hits, 1u);

    // Repeat from the same addr de-dupes into one row.
    sm.onObservation(wifiObs(kFlockMac, WifiType::Beacon, {}, 200), sink);
    ASSERT_EQ(sink.rows.size(), 1u);
    EXPECT_EQ(sink.rows.at(kFlockMac).hits, 2u);
    EXPECT_EQ(sink.rows.at(kFlockMac).lastSeen, 200u);
}

TEST(FlockWatch, SeededDbFlockIsNameOnlyAndDoesNotMatchByOui) {
    SignatureDb db = SignatureDb::seeded();
    FlockWatchSubmode sm(db);
    RecSink sink;
    sm.onObservation(wifiObs(kFlockMac, WifiType::Beacon, bytes("x")), sink);
    EXPECT_TRUE(sink.rows.empty());
}

TEST(FlockWatch, NonFlockVendorOuiIgnored) {
    // A Ring OUI is a Camera hit in the DB but not Flock: must be ignored.
    SignatureDb db = SignatureDb::seeded();
    FlockWatchSubmode sm(db);
    RecSink sink;
    sm.onObservation(wifiObs(Mac{0x18, 0x7F, 0x88, 1, 2, 3}, WifiType::Beacon, {}), sink);
    EXPECT_TRUE(sink.rows.empty());
}

TEST(FlockWatch, MatchesFlockByProbeSignature) {
    SignatureDb db = SignatureDb::seeded();
    FlockWatchSubmode sm(db);
    RecSink sink;

    sm.onObservation(wifiObs(kOther, WifiType::ProbeReq, bytes("xxDeFlockJoplin")), sink);
    ASSERT_EQ(sink.rows.size(), 1u);
    const Detection& d = sink.rows.at(kOther);
    EXPECT_EQ(d.category, Category::Camera);
    EXPECT_EQ(d.label, "Flock Safety?");  // SSID marker is an unverified lead -> Possible
    EXPECT_EQ(d.confidence, Confidence::Possible);
    EXPECT_EQ(d.addr, kOther);

    // Unrelated Wi-Fi frames: none.
    RecSink sink2;
    FlockWatchSubmode sm2(db);
    sm2.onObservation(wifiObs(kOther, WifiType::ProbeReq, bytes("HomeNetwork")), sink2);
    sm2.onObservation(wifiObs(kOther, WifiType::ProbeReq, {}), sink2);
    // Marker only counts on ProbeReq, not on a beacon.
    sm2.onObservation(wifiObs(kOther, WifiType::Beacon, bytes("deflock")), sink2);
    EXPECT_TRUE(sink2.rows.empty());
    EXPECT_EQ(sink2.detectionCalls, 0);
}

TEST(FlockWatch, CombinedEvidenceTakesStrongerConfidence) {
    // A ProbeReq from a Flock OUI (Likely) that ALSO carries the "deflock" marker (Possible)
    // reports the stronger tier, Likely, with the plain label.
    SignatureDb db = flockOuiDb();
    FlockWatchSubmode sm(db);
    RecSink sink;
    sm.onObservation(wifiObs(kFlockMac, WifiType::ProbeReq, bytes("deflock"), 100), sink);
    ASSERT_EQ(sink.rows.size(), 1u);
    const Detection& d = sink.rows.at(kFlockMac);
    EXPECT_EQ(d.confidence, Confidence::Likely);
    EXPECT_EQ(d.label, "Flock Safety");
}

TEST(FlockWatch, TruncatedSsidDoesNotOverread) {
    SignatureDb db = SignatureDb::seeded();
    FlockWatchSubmode sm(db);
    RecSink sink;
    sm.onObservation(wifiObs(kOther, WifiType::ProbeReq, {}), sink);
    sm.onObservation(wifiObs(kOther, WifiType::ProbeReq, {'d'}), sink);
    sm.onObservation(wifiObs(kOther, WifiType::ProbeReq, bytes("defloc")), sink);  // marker minus 1
    sm.onObservation(wifiObs(kOther, WifiType::ProbeReq, bytes("eflock")), sink);  // marker minus 1
    EXPECT_TRUE(sink.rows.empty());
    EXPECT_EQ(sink.detectionCalls, 0);

    // Exactly the marker (boundary) does match.
    sm.onObservation(wifiObs(kOther, WifiType::ProbeReq, bytes("deflock")), sink);
    EXPECT_EQ(sink.rows.size(), 1u);
}

TEST(FlockWatch, IgnoresBleObservations) {
    SignatureDb db = flockOuiDb();
    FlockWatchSubmode sm(db);
    RecSink sink;
    BleAdv a;
    a.addr = kFlockMac;
    a.name = "deflock";
    sm.onObservation(Observation{Band::Ble, 1, a}, sink);
    EXPECT_TRUE(sink.rows.empty());
}

TEST(FlockWatch, TickExpiresStaleRows) {
    SignatureDb db = SignatureDb::seeded();
    FlockWatchSubmode sm(db);
    RecSink sink;
    sm.onObservation(wifiObs(kOther, WifiType::ProbeReq, bytes("deflock"), 100), sink);
    sm.tick(100 + FlockWatchSubmode::kTtlMs + 1, sink);
    // After expiry a new sighting starts a fresh row (hits back to 1).
    sm.onObservation(wifiObs(kOther, WifiType::ProbeReq, bytes("deflock"), 400000), sink);
    EXPECT_EQ(sink.rows.at(kOther).hits, 1u);
}
