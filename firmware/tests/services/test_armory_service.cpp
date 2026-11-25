#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/armory/closeness.hpp"
#include "core/armory/scan_scheduler.hpp"
#include "core/armory/signature_db.hpp"
#include "core/armory/sim_scan_source.hpp"
#include "core/armory/watchlist.hpp"
#include "core/bus/bus.hpp"
#include "core/hal/sim_motion_hub.hpp"
#include "core/services/armory_service.hpp"

namespace {
using namespace totem;
using armory::Band;
using armory::Mac;
using armory::Submode;

constexpr Mac kDji{0x60, 0x60, 0x1F, 0xAA, 0xBB, 0xCC};
constexpr Mac kAxon{0x00, 0x25, 0xDF, 0x01, 0x02, 0x03};
constexpr Mac kTarget{0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
constexpr Mac kFlock{0x02, 0xF1, 0x0C, 0x00, 0x00, 0x01};

// SimBoard wrapper that counts buzz() calls.
struct CountingBoard : hal::IBoard {
    boards::SimBoard inner;
    struct H final : hal::IHaptics {
        int count = 0;
        uint8_t last = 0;
        void buzz(uint8_t e) override {
            ++count;
            last = e;
        }
    } h;
    hal::IClock& clock() override { return inner.clock(); }
    hal::IDisplay& display() override { return inner.display(); }
    hal::ITouch& touch() override { return inner.touch(); }
    hal::ICrown& crown() override { return inner.crown(); }
    hal::IHaptics& haptics() override { return h; }
};

struct Rig {
    ferrum::Bus bus;
    CountingBoard board;
    ServiceContext ctx{bus, board};
    armory::SimScanSource scan;
    armory::SignatureDb db = armory::SignatureDb::seeded();
    armory::Watchlist wl;
    ArmoryService svc{scan, db, wl};
    std::vector<ferrum::Event> detections, proximities, submodes;

    Rig() {
        svc.start(ctx);
        bus.subscribe("armory.detection", [this](const ferrum::Event& e) { detections.push_back(e); });
        bus.subscribe("armory.proximity", [this](const ferrum::Event& e) { proximities.push_back(e); });
        bus.subscribe("armory.submode", [this](const ferrum::Event& e) { submodes.push_back(e); });
    }

    void bleAdv(const Mac& a, int8_t rssi, uint64_t t = 0, std::optional<uint16_t> company = std::nullopt) {
        armory::BleAdv adv;
        adv.addr = a;
        adv.rssi = rssi;
        adv.companyId = company;
        scan.injectBle(adv, t);
    }
};

int64_t intOf(const ferrum::Value& m, const char* k) { return m.get(k)->as<int64_t>(); }

}  // namespace

TEST(ArmoryService, Name) {
    Rig r;
    EXPECT_STREQ(r.svc.name(), "armory");
}

TEST(ArmoryService, EnabledSubmodeRoutesAndEmitsDetection) {
    Rig r;
    r.svc.enable(Submode::Watchlist);
    r.bleAdv(kDji, -50);
    r.svc.tick(0);

    ASSERT_EQ(r.detections.size(), 1u);
    const ferrum::Value& v = r.detections[0].data;
    EXPECT_EQ(intOf(v, "band"), static_cast<int64_t>(Band::Ble));
    EXPECT_EQ(v.get("addr")->as<ferrum::Value::Bytes>(), (ferrum::Value::Bytes{0x60, 0x60, 0x1F, 0xAA, 0xBB, 0xCC}));
    EXPECT_EQ(intOf(v, "rssi"), -50);
    EXPECT_EQ(v.get("label")->as<std::string>(), "DJI");
    EXPECT_EQ(intOf(v, "submode"), static_cast<int64_t>(Submode::Watchlist));
    EXPECT_EQ(intOf(v, "hits"), 1);
    EXPECT_EQ(intOf(v, "category"), static_cast<int64_t>(armory::Category::Drone));
    EXPECT_EQ(r.board.h.count, 1);
    EXPECT_EQ(r.board.h.last, ArmoryService::kHapticDetect);
}

TEST(ArmoryService, HapticThrottledPerAddr) {
    Rig r;
    r.svc.enable(Submode::Watchlist);
    for (uint64_t i = 0; i < 5; ++i) {
        r.bleAdv(kDji, -50, i * 10);
        r.svc.tick(i * 10);
    }
    ASSERT_EQ(r.detections.size(), 5u);
    EXPECT_EQ(intOf(r.detections[4].data, "hits"), 5);
    EXPECT_EQ(r.board.h.count, 1);
}

// BleSurvey logs every nearby device; it must NOT buzz, or a crowded area is a haptic storm.
TEST(ArmoryService, BleSurveyDetectionDoesNotBuzz) {
    Rig r;
    r.svc.enable(Submode::BleSurvey);
    constexpr Mac kUnknown{0xAA, 0xAA, 0xAA, 0x11, 0x22, 0x33};  // matches no seed signature
    r.bleAdv(kUnknown, -50, 0);
    r.svc.tick(0);
    ASSERT_FALSE(r.detections.empty());  // the survey still logs it
    EXPECT_EQ(r.board.h.count, 0);       // but stays silent
}

TEST(ArmoryService, EnableAllRoutesBothBands) {
    Rig r;
    r.svc.enableAll();
    EXPECT_EQ(r.submodes.size(), 7u);
    for (const auto& e : r.submodes) EXPECT_TRUE(e.data.get("enabled")->as<bool>());

    r.bleAdv(kDji, -50);
    armory::WifiFrame f;
    f.addr2 = kFlock;
    f.rssi = -60;
    f.type = armory::WifiType::ProbeReq;
    f.ssid = {'d', 'e', 'f', 'l', 'o', 'c', 'k'};
    r.scan.injectWifi(f, 0);

    for (uint64_t t = 0; t <= 4 * armory::ScanScheduler::kDwellMs; t += armory::ScanScheduler::kDwellMs + 1)
        r.svc.tick(t);

    bool sawBle = false, sawWifi = false;
    for (const auto& e : r.detections) {
        if (intOf(e.data, "band") == static_cast<int64_t>(Band::Ble)) sawBle = true;
        if (intOf(e.data, "band") == static_cast<int64_t>(Band::Wifi24)) {
            sawWifi = true;
            EXPECT_EQ(intOf(e.data, "submode"), static_cast<int64_t>(Submode::FlockWatch));
        }
    }
    EXPECT_TRUE(sawBle);
    EXPECT_TRUE(sawWifi);
}

TEST(ArmoryService, WifiObsNotDeliveredToBleOnlySubmodes) {
    Rig r;
    r.svc.enable(Submode::Watchlist);  // BLE only
    armory::WifiFrame f;
    f.addr2 = kFlock;
    f.type = armory::WifiType::ProbeReq;
    f.ssid = {'d', 'e', 'f', 'l', 'o', 'c', 'k'};
    r.scan.injectWifi(f, 0);
    for (uint64_t t = 0; t < 2000; t += 100) r.svc.tick(t);
    EXPECT_TRUE(r.detections.empty());
}

TEST(ArmoryService, DisabledSubmodeProducesNothing) {
    Rig r;
    r.svc.enable(Submode::Watchlist);
    r.svc.disable(Submode::Watchlist);
    ASSERT_EQ(r.submodes.size(), 2u);
    EXPECT_FALSE(r.submodes[1].data.get("enabled")->as<bool>());
    EXPECT_EQ(intOf(r.submodes[1].data, "submode"), static_cast<int64_t>(Submode::Watchlist));
    r.bleAdv(kDji, -50);
    r.svc.tick(0);
    EXPECT_TRUE(r.detections.empty());
    EXPECT_EQ(r.board.h.count, 0);
}

TEST(ArmoryService, DisableAllStopsEverything) {
    Rig r;
    r.svc.enableAll();
    r.svc.disableAll();
    for (auto m : {Submode::Watchlist, Submode::Foxhunter, Submode::FlockWatch, Submode::DroneWatch,
                   Submode::BleSurvey, Submode::Sentinel, Submode::TrackerWatch})
        EXPECT_FALSE(r.svc.enabled(m));
    r.bleAdv(kDji, -50);
    r.svc.tick(0);
    EXPECT_TRUE(r.detections.empty());
}

TEST(ArmoryService, SentinelCadenceDistinctFromFoxhunter) {
    Rig r;
    r.svc.enable(Submode::Sentinel);
    r.bleAdv(kAxon, -60);
    r.svc.tick(0);
    ASSERT_EQ(r.proximities.size(), 1u);
    EXPECT_EQ(intOf(r.proximities[0].data, "submode"), static_cast<int64_t>(Submode::Sentinel));
    EXPECT_EQ(intOf(r.proximities[0].data, "closeness"), armory::rssiToCloseness(-60));
    EXPECT_EQ(r.proximities[0].data.get("addr")->as<ferrum::Value::Bytes>().size(), 6u);
    const uint8_t sentinelEffect = r.board.h.last;

    r.svc.disable(Submode::Sentinel);
    r.svc.enable(Submode::Foxhunter);
    r.svc.foxhunterLock(kTarget);
    r.bleAdv(kTarget, -60, 10);
    r.svc.tick(10);
    ASSERT_EQ(r.proximities.size(), 2u);
    EXPECT_EQ(intOf(r.proximities[1].data, "submode"), static_cast<int64_t>(Submode::Foxhunter));
    const uint8_t foxEffect = r.board.h.last;

    EXPECT_NE(sentinelEffect, foxEffect);
    EXPECT_GE(sentinelEffect, ArmoryService::kHapticSentryBase);
    EXPECT_GE(foxEffect, ArmoryService::kHapticFoxBase);
    EXPECT_LT(foxEffect, ArmoryService::kHapticSentryBase);
}

TEST(ArmoryService, FoxhunterCadenceScalesWithCloseness) {
    Rig r;
    r.svc.enable(Submode::Foxhunter);
    r.svc.foxhunterLock(kTarget);
    r.bleAdv(kTarget, -95, 0);
    r.svc.tick(0);
    const uint8_t far = r.board.h.last;
    r.bleAdv(kTarget, -45, 10);
    r.svc.tick(10);
    const uint8_t near = r.board.h.last;
    EXPECT_GT(near, far);
}

TEST(ArmoryService, BeforeStartIsHarmless) {
    armory::SimScanSource scan;
    auto db = armory::SignatureDb::seeded();
    armory::Watchlist wl;
    ArmoryService svc(scan, db, wl);
    svc.enable(Submode::Watchlist);  // not started: no-op
    svc.tick(0);
    EXPECT_FALSE(svc.enabled(Submode::Watchlist));
}

// ---- co-travel (A-4): motion hub events + tracker sightings -> escalated detection ----

namespace {
struct TrackerRig : Rig {
    hal::SimMotionHub hub;
    std::vector<uint8_t> effects;
    uint64_t t = 1000;

    void pumpMotion() {
        std::vector<hal::MotionEvent> evs;
        hub.poll(evs);
        for (const auto& e : evs) svc.onMotion(e);
    }
    // Hear the tag 60 times over 35 minutes, walking `metresPerStep` between sightings.
    void follow(uint32_t metresPerStep, int steps = 60) {
        for (int i = 0; i < steps; ++i) {
            t += 35000;
            if (metresPerStep) hub.inject({hal::MotionKind::Pdr, t, metresPerStep * 100, 0});
            pumpMotion();
            armory::BleAdv adv;
            adv.addr = kTarget;
            adv.rssi = -60;
            adv.serviceData.push_back(armory::ServiceData{0xFCB2, {0x01, 0x00}});
            scan.injectBle(adv, t);
            const int before = board.h.count;
            svc.tick(t);
            if (board.h.count != before) effects.push_back(board.h.last);
        }
    }
};
bool coTravel(const ferrum::Event& e) { return e.data.get("cotravel")->as<bool>(); }
}  // namespace

TEST(ArmoryService, CoTravelEscalatesOnceWithItsOwnHaptic) {
    TrackerRig r;
    r.svc.enable(Submode::TrackerWatch);
    r.follow(10);
    ASSERT_EQ(r.detections.size(), 60u);
    ASSERT_NE(r.detections.front().data.get("cotravel"), nullptr);
    EXPECT_FALSE(coTravel(r.detections.front()));
    EXPECT_TRUE(coTravel(r.detections.back()));
    EXPECT_EQ(r.effects, (std::vector<uint8_t>{ArmoryService::kHapticDetect, ArmoryService::kHapticCoTravel}));
    r.follow(10, 20);  // stays escalated: no buzz per sighting
    EXPECT_EQ(r.effects.size(), 2u);
}

TEST(ArmoryService, NoCoTravelWithoutMotionEvents) {
    TrackerRig r;
    r.svc.enable(Submode::TrackerWatch);
    r.follow(0, 200);
    ASSERT_EQ(r.detections.size(), 200u);
    EXPECT_FALSE(coTravel(r.detections.back()));
    EXPECT_EQ(r.effects, (std::vector<uint8_t>{ArmoryService::kHapticDetect}));
}

TEST(ArmoryService, MotionWithTrackerWatchDisabledOrBeforeStartIsHarmless) {
    armory::SimScanSource scan;
    auto db = armory::SignatureDb::seeded();
    armory::Watchlist wl;
    ArmoryService notStarted(scan, db, wl);
    notStarted.onMotion({hal::MotionKind::Pdr, 1, 100, 0});
    TrackerRig r;
    r.follow(10);
    EXPECT_TRUE(r.detections.empty());
    EXPECT_TRUE(r.effects.empty());
}

TEST(ArmoryService, OtherSubmodesNeverReportCoTravel) {
    Rig r;
    r.svc.enable(Submode::Watchlist);
    r.bleAdv(kDji, -50);
    r.svc.tick(0);
    ASSERT_EQ(r.detections.size(), 1u);
    ASSERT_NE(r.detections[0].data.get("cotravel"), nullptr);
    EXPECT_FALSE(coTravel(r.detections[0]));
}

TEST(ArmoryService, CoTravelHapticIsDistinct) {
    for (uint8_t other : {uint8_t{1}, uint8_t{2}, ArmoryService::kHapticDetect, ArmoryService::kHapticFoxBase,
                          ArmoryService::kHapticSentryBase})
        EXPECT_NE(ArmoryService::kHapticCoTravel, other);
    EXPECT_LT(ArmoryService::kHapticCoTravel, ArmoryService::kHapticFoxBase);
}
