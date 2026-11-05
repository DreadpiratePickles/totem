#include <gtest/gtest.h>

#include <map>

#include "core/armory/detection.hpp"
#include "core/armory/signature_db.hpp"
#include "core/armory/submode.hpp"
#include "core/armory/submodes/blesurvey_submode.hpp"
#include "core/armory/submodes/watchlist_submode.hpp"
#include "core/armory/watchlist.hpp"

using namespace totem::armory;

namespace {

// Recording sink. onDetection is an upsert keyed by addr only (each test drives a single
// submode, so source is constant): a submode re-emits the updated row on every repeat, and
// the sink keeps one logical row per addr. detectionCalls counts raw emissions.
struct RecSink : DetectSink {
    std::map<Mac, Detection> rows;
    int detectionCalls{0};
    std::vector<Proximity> prox;
    void onDetection(const Detection& d) override {
        ++detectionCalls;
        rows[d.addr] = d;
    }
    void onProximity(const Proximity& p) override { prox.push_back(p); }
};

constexpr Mac kDji{0x60, 0x60, 0x1F, 0x01, 0x02, 0x03};
constexpr Mac kOther{0x02, 0x11, 0x22, 0x33, 0x44, 0x55};

Observation bleObs(const Mac& addr, uint64_t t, int8_t rssi = -60, std::string name = {}) {
    BleAdv a;
    a.addr = addr;
    a.rssi = rssi;
    a.name = std::move(name);
    return Observation{Band::Ble, t, a};
}

}  // namespace

TEST(WatchlistSubmode, EmitsDetectionOnMatchAndDedupes) {
    SignatureDb db = SignatureDb::seeded();
    Watchlist wl;
    WatchlistSubmode sm(db, wl);
    EXPECT_EQ(sm.id(), Submode::Watchlist);
    EXPECT_EQ(sm.bands(), static_cast<uint8_t>(Band::Ble));

    RecSink sink;
    sm.onObservation(bleObs(kDji, 1000), sink);
    sm.onObservation(bleObs(kDji, 2500, -50), sink);

    // The submode itself re-emitted (not just the sink collapsing): two onDetection calls.
    EXPECT_EQ(sink.detectionCalls, 2);
    ASSERT_EQ(sink.rows.size(), 1u);
    const Detection& d = sink.rows.at(kDji);
    EXPECT_EQ(d.hits, 2u);
    EXPECT_EQ(d.firstSeen, 1000u);
    EXPECT_EQ(d.lastSeen, 2500u);
    EXPECT_GT(d.lastSeen, d.firstSeen);
    EXPECT_EQ(d.rssi, -50);
    EXPECT_EQ(d.category, Category::Drone);
    EXPECT_EQ(d.source, Submode::Watchlist);
    EXPECT_EQ(d.band, Band::Ble);
    EXPECT_NE(d.label.find("DJI"), std::string::npos);

    // Non-matching adv: no new detection.
    const int before = sink.detectionCalls;
    sm.onObservation(bleObs(kOther, 3000), sink);
    EXPECT_EQ(sink.detectionCalls, before);
    EXPECT_EQ(sink.rows.size(), 1u);
}

TEST(WatchlistSubmode, FallsBackToUserWatchlistTag) {
    SignatureDb db;  // empty: nothing matches the signature db
    Watchlist wl;
    WatchEntry e;
    e.mac = kOther;
    e.tag = "my-target";
    wl.add(e);
    WatchlistSubmode sm(db, wl);

    RecSink sink;
    sm.onObservation(bleObs(kOther, 10), sink);
    ASSERT_EQ(sink.rows.size(), 1u);
    EXPECT_EQ(sink.rows.at(kOther).label, "my-target");
    EXPECT_EQ(sink.rows.at(kOther).category, Category::Unknown);
}

TEST(WatchlistSubmode, IgnoresNonBleObservations) {
    SignatureDb db = SignatureDb::seeded();
    Watchlist wl;
    WatchlistSubmode sm(db, wl);
    RecSink sink;
    WifiFrame f;
    f.addr2 = kDji;
    sm.onObservation(Observation{Band::Wifi24, 5, f}, sink);
    EXPECT_EQ(sink.detectionCalls, 0);
}

TEST(BleSurveySubmode, LogsEveryAdvVendorWhenKnown) {
    SignatureDb db = SignatureDb::seeded();
    BleSurveySubmode sm(db);
    EXPECT_EQ(sm.id(), Submode::BleSurvey);
    EXPECT_EQ(sm.bands(), static_cast<uint8_t>(Band::Ble));

    RecSink sink;
    sm.onObservation(bleObs(kDji, 100), sink);
    sm.onObservation(bleObs(kOther, 200), sink);
    ASSERT_EQ(sink.rows.size(), 2u);
    EXPECT_NE(sink.rows.at(kDji).label.find("DJI"), std::string::npos);
    EXPECT_EQ(sink.rows.at(kOther).label, "unknown");
    EXPECT_EQ(sink.rows.at(kOther).source, Submode::BleSurvey);

    // Repeat from the unknown addr: still one row, hits bumped.
    sm.onObservation(bleObs(kOther, 450), sink);
    ASSERT_EQ(sink.rows.size(), 2u);
    EXPECT_EQ(sink.rows.at(kOther).hits, 2u);
    EXPECT_EQ(sink.rows.at(kOther).lastSeen, 450u);
    EXPECT_EQ(sink.rows.at(kOther).firstSeen, 200u);
}

TEST(BleSurveySubmode, TickExpiresStaleRows) {
    SignatureDb db = SignatureDb::seeded();
    BleSurveySubmode sm(db);
    RecSink sink;
    sm.onObservation(bleObs(kOther, 1000), sink);
    sm.tick(1000 + BleSurveySubmode::kTtlMs + 1, sink);  // row expired from the table
    sm.onObservation(bleObs(kOther, 1000 + BleSurveySubmode::kTtlMs + 2), sink);
    // Re-created as a fresh row: hits restarts at 1 (sink upserts by addr, so it shows 1).
    EXPECT_EQ(sink.rows.at(kOther).hits, 1u);
}

TEST(BleSurveySubmode, IgnoresNonBleObservations) {
    SignatureDb db = SignatureDb::seeded();
    BleSurveySubmode sm(db);
    RecSink sink;
    WifiFrame f;
    sm.onObservation(Observation{Band::Wifi24, 5, f}, sink);
    sm.tick(1000, sink);
    EXPECT_EQ(sink.detectionCalls, 0);
    EXPECT_TRUE(sink.prox.empty());
}

TEST(BleSurveySubmode, RandomUnknownGetsFingerprintTagPublicDoesNot) {
    SignatureDb db = SignatureDb::seeded();  // no match for these adverts
    BleSurveySubmode sm(db);
    RecSink sink;

    auto adv = [](const Mac& addr, BleAddrType t) {
        BleAdv a;
        a.addr = addr;
        a.rssi = -55;
        a.serviceUuids = {0x180F, 0x1812};  // generic Battery/HID; not in the seeded DB
        a.companyId = 0x00E0;               // not a seeded vendor
        a.addrType = t;
        return a;
    };

    // Public unknown: plain "unknown" (its address is a stable handle already).
    Mac pub{0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
    sm.onObservation(Observation{Band::Ble, 10, adv(pub, BleAddrType::Public)}, sink);
    EXPECT_EQ(sink.rows.at(pub).label, "unknown");

    // Two DIFFERENT random addresses with the SAME advertising shape (a device that rotated its
    // MAC): both get the same fingerprint tag, so they are correlatable despite distinct addresses.
    Mac r1{0x7A, 0x11, 0x22, 0x33, 0x44, 0x55};
    Mac r2{0x4B, 0x66, 0x77, 0x88, 0x99, 0xAA};
    sm.onObservation(Observation{Band::Ble, 20, adv(r1, BleAddrType::RandomResolvable)}, sink);
    sm.onObservation(Observation{Band::Ble, 30, adv(r2, BleAddrType::RandomResolvable)}, sink);
    const std::string& l1 = sink.rows.at(r1).label;
    const std::string& l2 = sink.rows.at(r2).label;
    EXPECT_EQ(l1.rfind("unknown ~", 0), 0u);  // starts with the tagged form
    EXPECT_EQ(l1, l2);                         // same shape -> same tag
    EXPECT_NE(l1, "unknown");
}
