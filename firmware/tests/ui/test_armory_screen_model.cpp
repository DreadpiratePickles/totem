// Model-binding test for totem::ui::ArmoryScreenModel. onEvent folds the armory.submode /
// armory.detection / armory.proximity bus events -- the EXACT ferrum::Value::Map shapes
// ArmoryService emits (see core/services/armory_service.hpp) -- into a six-tile toggle strip
// and a most-recent-first detection feed. No LVGL / no display: keeps totem_tests LVGL-free.
#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "core/armory/detection.hpp"
#include "boards/sim/sim_board.hpp"
#include "core/armory/observation.hpp"
#include "core/armory/scan_scheduler.hpp"
#include "core/armory/signature.hpp"
#include "core/armory/signature_db.hpp"
#include "core/armory/sim_scan_source.hpp"
#include "core/armory/watchlist.hpp"
#include "core/bus/bus.hpp"
#include "core/services/armory_service.hpp"
#include "core/ui/armory_screen_model.hpp"

namespace {

using totem::armory::Band;
using totem::armory::Category;
using totem::armory::Mac;
using totem::armory::Submode;

ferrum::Value macValue(const Mac& m) {
    return ferrum::Value(ferrum::Value::Bytes(m.begin(), m.end()));
}

// armory.submode payload, byte-for-byte the Map ArmoryService::setEnabled_ emits.
ferrum::Event submodeEvent(Submode m, bool enabled) {
    return ferrum::Event{"armory.submode",
                         ferrum::Value(ferrum::Value::Map{
                             {"submode", ferrum::Value(static_cast<int64_t>(m))},
                             {"enabled", ferrum::Value(enabled)}})};
}

// armory.detection payload, byte-for-byte the Map ArmoryService::onDetection emits.
ferrum::Event detectionEvent(Band band, const Mac& addr, int rssi, const std::string& label,
                             Submode src, uint32_t hits, Category cat) {
    return ferrum::Event{"armory.detection",
                         ferrum::Value(ferrum::Value::Map{
                             {"band", ferrum::Value(static_cast<int64_t>(band))},
                             {"addr", macValue(addr)},
                             {"rssi", ferrum::Value(static_cast<int64_t>(rssi))},
                             {"label", ferrum::Value(label)},
                             {"submode", ferrum::Value(static_cast<int64_t>(src))},
                             {"hits", ferrum::Value(static_cast<int64_t>(hits))},
                             {"category", ferrum::Value(static_cast<int64_t>(cat))}})};
}

// armory.proximity payload, byte-for-byte the Map ArmoryService::onProximity emits.
ferrum::Event proximityEvent(const Mac& addr, int rssi, int closeness, Submode src) {
    return ferrum::Event{"armory.proximity",
                         ferrum::Value(ferrum::Value::Map{
                             {"addr", macValue(addr)},
                             {"rssi", ferrum::Value(static_cast<int64_t>(rssi))},
                             {"closeness", ferrum::Value(static_cast<int64_t>(closeness))},
                             {"submode", ferrum::Value(static_cast<int64_t>(src))}})};
}

constexpr Mac kDji{0x60, 0x60, 0x1F, 0xAA, 0xBB, 0xCC};
constexpr Mac kAxon{0x00, 0x25, 0xDF, 0x01, 0x02, 0x03};

const totem::ui::SubmodeTile& tileOf(const totem::ui::ArmoryScreenModel& m, Submode s) {
    return m.tiles()[static_cast<size_t>(s)];
}

}  // namespace

TEST(ArmoryScreenModel, BuildsTilesAndRowsFromBusEvents) {
    ferrum::Bus bus;
    totem::ui::ArmoryScreenModel model;
    bus.subscribe("armory.submode", [&](const ferrum::Event& e) { model.onEvent(e); });
    bus.subscribe("armory.detection", [&](const ferrum::Event& e) { model.onEvent(e); });

    bus.publish(submodeEvent(Submode::Watchlist, true));
    bus.publish(detectionEvent(Band::Ble, kDji, -60, "DJI", Submode::Watchlist, 1, Category::Drone));

    EXPECT_TRUE(tileOf(model, Submode::Watchlist).enabled);
    ASSERT_EQ(model.rows().size(), 1u);
    EXPECT_EQ(model.rows()[0].label, "DJI");
    EXPECT_EQ(model.rows()[0].cat, Category::Drone);
    EXPECT_EQ(model.rows()[0].source, Submode::Watchlist);
    EXPECT_EQ(model.rows()[0].rssi, -60);
    EXPECT_EQ(model.rows()[0].hits, 1u);
}

TEST(ArmoryScreenModel, TilesStartDisabledWithLabelsAndToggleBack) {
    totem::ui::ArmoryScreenModel model;
    const char* labels[] = {"Watchlist", "Foxhunter", "FlockWatch", "DroneWatch",
                            "BleSurvey", "Sentinel",  "TrackerWatch"};
    for (size_t i = 0; i < 7; ++i) {
        EXPECT_EQ(model.tiles()[i].id, static_cast<Submode>(i));
        EXPECT_STREQ(model.tiles()[i].label, labels[i]);
        EXPECT_FALSE(model.tiles()[i].enabled);
    }
    model.onEvent(submodeEvent(Submode::Sentinel, true));
    EXPECT_TRUE(tileOf(model, Submode::Sentinel).enabled);
    EXPECT_FALSE(tileOf(model, Submode::Watchlist).enabled);
    model.onEvent(submodeEvent(Submode::Sentinel, false));
    EXPECT_FALSE(tileOf(model, Submode::Sentinel).enabled);
}

TEST(ArmoryScreenModel, DetectionUpsertsBySubmodeAndAddrMostRecentFirst) {
    totem::ui::ArmoryScreenModel model;
    model.onEvent(detectionEvent(Band::Ble, kDji, -70, "DJI", Submode::Watchlist, 1, Category::Drone));
    model.onEvent(detectionEvent(Band::Ble, kAxon, -50, "Axon", Submode::Watchlist, 1, Category::Bodycam));
    ASSERT_EQ(model.rows().size(), 2u);
    EXPECT_EQ(model.rows()[0].label, "Axon");  // most recent first

    // Repeat from the DJI addr: same (submode, addr) -> upsert (no new row), moved to front.
    model.onEvent(detectionEvent(Band::Ble, kDji, -55, "DJI", Submode::Watchlist, 2, Category::Drone));
    ASSERT_EQ(model.rows().size(), 2u);
    EXPECT_EQ(model.rows()[0].label, "DJI");
    EXPECT_EQ(model.rows()[0].rssi, -55);
    EXPECT_EQ(model.rows()[0].hits, 2u);

    // Same addr from a DIFFERENT submode is a distinct row (key = (submode, addr)).
    model.onEvent(detectionEvent(Band::Ble, kDji, -55, "DJI", Submode::DroneWatch, 1, Category::Drone));
    EXPECT_EQ(model.rows().size(), 3u);
    EXPECT_EQ(model.rows()[0].source, Submode::DroneWatch);
}

TEST(ArmoryScreenModel, ProximityUpdatesMatchingRowRssiOnly) {
    totem::ui::ArmoryScreenModel model;
    model.onEvent(detectionEvent(Band::Ble, kDji, -80, "DJI", Submode::Foxhunter, 1, Category::Unknown));
    model.onEvent(proximityEvent(kDji, -40, 200, Submode::Foxhunter));
    ASSERT_EQ(model.rows().size(), 1u);
    EXPECT_EQ(model.rows()[0].rssi, -40);

    // A proximity for an addr with no row does not create one.
    model.onEvent(proximityEvent(kAxon, -40, 200, Submode::Foxhunter));
    EXPECT_EQ(model.rows().size(), 1u);
}

TEST(ArmoryScreenModel, MalformedEventsAreIgnored) {
    totem::ui::ArmoryScreenModel model;
    model.onEvent(ferrum::Event{"armory.detection", ferrum::Value(int64_t{1})});  // non-map
    model.onEvent(ferrum::Event{"armory.submode", ferrum::Value(ferrum::Value::Map{
                                                      {"submode", ferrum::Value(int64_t{99})},
                                                      {"enabled", ferrum::Value(true)}})});  // OOR
    model.onEvent(ferrum::Event{"armory.detection",
                                ferrum::Value(ferrum::Value::Map{
                                    {"addr", ferrum::Value(ferrum::Value::Bytes{1, 2, 3})},  // 3 bytes
                                    {"submode", ferrum::Value(int64_t{0})}})});
    model.onEvent(ferrum::Event{"other.topic", ferrum::Value(ferrum::Value::Map{})});
    EXPECT_TRUE(model.rows().empty());
    for (const auto& t : model.tiles()) EXPECT_FALSE(t.enabled);
}

// End-to-end: the REAL ArmoryService publishes; the model consumes -- guards producer/consumer
// key + type divergence (the hand-built events above mirror the service, this proves it).
TEST(ArmoryScreenModel, ConsumesRealArmoryServiceEvents) {
    ferrum::Bus bus;
    totem::boards::SimBoard board;
    totem::ServiceContext ctx{bus, board};
    totem::armory::SimScanSource scan;
    totem::armory::SignatureDb db = totem::armory::SignatureDb::seeded();
    totem::armory::Watchlist wl;
    totem::ArmoryService svc{scan, db, wl};

    totem::ui::ArmoryScreenModel model;
    for (const char* t : {"armory.submode", "armory.detection", "armory.proximity"})
        bus.subscribe(t, [&](const ferrum::Event& e) { model.onEvent(e); });
    svc.start(ctx);

    svc.enableAll();
    for (const auto& t : model.tiles()) EXPECT_TRUE(t.enabled);

    totem::armory::BleAdv dji;
    dji.addr = kDji;
    dji.rssi = -58;
    scan.injectBle(dji, 0);
    totem::armory::WifiFrame f;
    f.addr2 = {0x02, 0xF1, 0x0C, 0x00, 0x00, 0x01};
    f.rssi = -64;
    f.type = totem::armory::WifiType::ProbeReq;
    f.ssid = {'d', 'e', 'f', 'l', 'o', 'c', 'k'};
    scan.injectWifi(f, 0);
    for (uint64_t t = 0; t <= 4 * totem::armory::ScanScheduler::kDwellMs;
         t += totem::armory::ScanScheduler::kDwellMs + 1)
        svc.tick(t);

    bool sawDji = false, sawFlock = false;
    for (const auto& r : model.rows()) {
        if (r.label == "DJI" && r.cat == Category::Drone && r.source == Submode::Watchlist) sawDji = true;
        // "deflock" probe is a Possible-tier lead -> honest "Flock Safety?" label.
        if (r.label == "Flock Safety?" && r.cat == Category::Camera && r.source == Submode::FlockWatch)
            sawFlock = true;
    }
    EXPECT_TRUE(sawDji);
    EXPECT_TRUE(sawFlock);

    svc.disable(Submode::Sentinel);
    EXPECT_FALSE(tileOf(model, Submode::Sentinel).enabled);
}
