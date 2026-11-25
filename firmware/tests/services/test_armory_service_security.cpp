#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/armory/scan_scheduler.hpp"
#include "core/armory/signature_db.hpp"
#include "core/armory/sim_scan_source.hpp"
#include "core/armory/watchlist.hpp"
#include "core/bus/bus.hpp"
#include "core/services/armory_service.hpp"

namespace {
using namespace totem;
using armory::Mac;
using armory::Submode;
using ferrum::Command;
using ferrum::Source;
using ferrum::Tier;
using ferrum::Value;

constexpr Mac kDji{0x60, 0x60, 0x1F, 0xAA, 0xBB, 0xCC};
constexpr Mac kTarget{0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
constexpr Mac kFlock{0x02, 0xF1, 0x0C, 0x00, 0x00, 0x01};
constexpr Mac kPlain{0x02, 0x99, 0x88, 0x77, 0x66, 0x55};

constexpr Submode kAllModes[] = {Submode::Watchlist, Submode::Foxhunter,  Submode::FlockWatch,
                                 Submode::DroneWatch, Submode::BleSurvey,  Submode::Sentinel,
                                 Submode::TrackerWatch};

struct Rig {
    ferrum::Bus bus;
    boards::SimBoard board;
    ServiceContext ctx{bus, board};
    armory::SimScanSource scan;
    armory::SignatureDb db = armory::SignatureDb::seeded();
    armory::Watchlist wl;
    ArmoryService svc{scan, db, wl};
    std::vector<ferrum::Event> detections, proximities;
    uint32_t nonce = 1;

    Rig() {
        svc.start(ctx);
        bus.subscribe("armory.detection", [this](const ferrum::Event& e) { detections.push_back(e); });
        bus.subscribe("armory.proximity", [this](const ferrum::Event& e) { proximities.push_back(e); });
    }

    ferrum::CommandResult local(const std::string& action, Value args, Tier tier = Tier::T1) {
        return bus.dispatch(Command{action, std::move(args), tier, nonce++, Source::Local});
    }

    void bleAdv(const Mac& a, int8_t rssi, uint64_t t = 0, std::string name = {}) {
        armory::BleAdv adv;
        adv.addr = a;
        adv.rssi = rssi;
        adv.name = std::move(name);
        scan.injectBle(adv, t);
    }
};

Value macBytes(const Mac& m) { return Value(Value::Bytes(m.begin(), m.end())); }
Value submodeArg(Submode m) { return Value(Value::Map{{"submode", Value(static_cast<int64_t>(m))}}); }

}  // namespace

TEST(ArmorySec, EnableCommandTogglesSubmode) {
    Rig r;
    EXPECT_EQ(r.local("armory.enable", submodeArg(Submode::Watchlist)).code, 0);
    EXPECT_TRUE(r.svc.enabled(Submode::Watchlist));
    r.bleAdv(kDji, -50);
    r.svc.tick(0);
    EXPECT_EQ(r.detections.size(), 1u);

    EXPECT_EQ(r.local("armory.disable", submodeArg(Submode::Watchlist)).code, 0);
    EXPECT_FALSE(r.svc.enabled(Submode::Watchlist));
}

TEST(ArmorySec, EnableAllCommand) {
    Rig r;
    EXPECT_EQ(r.local("armory.enable_all", Value(Value::Map{})).code, 0);
    for (auto m : kAllModes) EXPECT_TRUE(r.svc.enabled(m));

    r.bleAdv(kDji, -50);
    armory::WifiFrame f;
    f.addr2 = kFlock;
    f.type = armory::WifiType::ProbeReq;
    f.ssid = {'d', 'e', 'f', 'l', 'o', 'c', 'k'};
    r.scan.injectWifi(f, 0);
    for (uint64_t t = 0; t <= 4 * armory::ScanScheduler::kDwellMs; t += armory::ScanScheduler::kDwellMs + 1)
        r.svc.tick(t);
    bool ble = false, wifi = false;
    for (const auto& e : r.detections) {
        int64_t b = e.data.get("band")->as<int64_t>();
        if (b == static_cast<int64_t>(armory::Band::Ble)) ble = true;
        if (b == static_cast<int64_t>(armory::Band::Wifi24)) wifi = true;
    }
    EXPECT_TRUE(ble);
    EXPECT_TRUE(wifi);

    EXPECT_EQ(r.local("armory.disable_all", Value(Value::Map{})).code, 0);
    for (auto m : kAllModes) EXPECT_FALSE(r.svc.enabled(m));
}

TEST(ArmorySec, FoxhunterLockCommand) {
    Rig r;
    r.svc.enable(Submode::Foxhunter);
    EXPECT_EQ(r.local("armory.foxhunter.lock", Value(Value::Map{{"addr", macBytes(kTarget)}})).code, 0);
    r.bleAdv(kTarget, -60, 0);
    r.svc.tick(0);
    ASSERT_EQ(r.proximities.size(), 1u);
    EXPECT_EQ(r.proximities[0].data.get("addr")->as<Value::Bytes>(), Value::Bytes(kTarget.begin(), kTarget.end()));
}

TEST(ArmorySec, WatchlistAddCommand) {
    Rig r;
    r.svc.enable(Submode::Watchlist);
    auto res = r.local("armory.watchlist.add",
                       Value(Value::Map{{"name", Value(std::string("evilcam"))}, {"tag", Value(std::string("mine"))}}));
    EXPECT_EQ(res.code, 0);
    EXPECT_EQ(r.wl.size(), 1u);
    r.bleAdv(kPlain, -50, 0, "EvilCam-01");
    r.svc.tick(0);
    ASSERT_EQ(r.detections.size(), 1u);
    EXPECT_EQ(r.detections[0].data.get("label")->as<std::string>(), "mine");

    EXPECT_EQ(r.local("armory.watchlist.add", Value(Value::Map{{"oui", Value(Value::Bytes{1, 2, 3})}})).code, 0);
    EXPECT_EQ(r.local("armory.watchlist.add", Value(Value::Map{{"mac", macBytes(kTarget)}})).code, 0);
    EXPECT_EQ(r.local("armory.watchlist.add", Value(Value::Map{{"uuid", Value(int64_t{0xFE2C})}})).code, 0);
    EXPECT_EQ(r.local("armory.watchlist.add", Value(Value::Map{{"companyId", Value(int64_t{0x004C})}})).code, 0);
    EXPECT_EQ(r.wl.size(), 5u);
}

TEST(ArmorySec, SelfTestIsTier3) {
    Rig r;
    auto res = r.bus.dispatch(Command{"armory.self_test", Value(Value::Map{}), Tier::T3, 7, Source::External});
    EXPECT_EQ(res.code, 202);
    // Local claiming T1: the registered tier (T3) still wins -> 202, never executed.
    res = r.local("armory.self_test", Value(Value::Map{}), Tier::T1);
    EXPECT_EQ(res.code, 202);
    for (auto m : kAllModes) EXPECT_FALSE(r.svc.enabled(m));
    EXPECT_EQ(r.wl.size(), 0u);
    EXPECT_TRUE(r.detections.empty());
}

TEST(ArmorySec, ExternalPrivilegedRefused) {
    Rig r;
    // An External caller claiming T2 on an armory action is refused by the platform gate.
    auto res = r.bus.dispatch(Command{"armory.enable_all", Value(Value::Map{}), Tier::T2, 1, Source::External});
    EXPECT_EQ(res.code, 403);
    for (auto m : kAllModes) EXPECT_FALSE(r.svc.enabled(m));
    // A T3 claim is a challenge (202), still not executed.
    res = r.bus.dispatch(Command{"armory.foxhunter.lock", Value(Value::Map{{"addr", macBytes(kTarget)}}),
                                 Tier::T3, 2, Source::External});
    EXPECT_EQ(res.code, 202);
    // An untagged-style External command at the real T1 tier is the only thing that may run;
    // enabling is ordinary user config, so this one is allowed by the gate.
    res = r.bus.dispatch(Command{"armory.enable_all", Value(Value::Map{}), Tier::T1, 3, Source::External});
    EXPECT_EQ(res.code, 0);
}

TEST(ArmorySec, ObservationNeverDispatches) {
    Rig r;
    // Spy: replace every command handler a hostile frame might name with one that records the
    // call. Any dispatch caused by an observation would be caught.
    int dispatched = 0;
    for (const char* a : {"armory.enable", "armory.disable", "armory.enable_all", "armory.disable_all",
                          "armory.watchlist.add", "armory.foxhunter.lock", "armory.self_test", "mesh.send",
                          "contact.verify", "mesh.identity.reset"}) {
        r.bus.registerHandler(a, Tier::T1, [&dispatched](const Command&) {
            ++dispatched;
            return ferrum::CommandResult{0, {}};
        });
    }
    r.svc.enable(Submode::BleSurvey);
    r.bleAdv(kDji, -50, 0, "armory.enable_all");
    r.bleAdv(kPlain, -50, 1, "armory.foxhunter.lock");
    r.bleAdv(kTarget, -50, 2, "{\"action\":\"armory.enable_all\"}");
    for (uint64_t t = 0; t < 3 * armory::ScanScheduler::kDwellMs; t += 100) r.svc.tick(t);

    EXPECT_EQ(dispatched, 0);
    // No privileged / configuration state changed: only BleSurvey (enabled by the test) is on.
    for (auto m : kAllModes) EXPECT_EQ(r.svc.enabled(m), m == Submode::BleSurvey);
    EXPECT_EQ(r.wl.size(), 0u);
    EXPECT_FALSE(r.detections.empty());  // events DID fire (the observation was processed)
}

TEST(ArmorySec, GarbageArgsAreRejectedSafely) {
    Rig r;
    const int bad = ArmoryService::kBadArgs;
    EXPECT_EQ(r.local("armory.enable", Value()).code, bad);                  // null args
    EXPECT_EQ(r.local("armory.enable", Value(std::string("x"))).code, bad);  // non-map
    EXPECT_EQ(r.local("armory.enable", Value(Value::Map{})).code, bad);      // missing
    EXPECT_EQ(r.local("armory.enable", Value(Value::Map{{"submode", Value(std::string("0"))}})).code, bad);
    EXPECT_EQ(r.local("armory.enable", Value(Value::Map{{"submode", Value(int64_t{99})}})).code, bad);
    EXPECT_EQ(r.local("armory.enable", Value(Value::Map{{"submode", Value(int64_t{-1})}})).code, bad);
    EXPECT_EQ(r.local("armory.disable", Value(Value::Map{{"submode", Value(int64_t{7})}})).code, bad);
    EXPECT_EQ(r.local("armory.foxhunter.lock", Value(Value::Map{{"addr", Value(Value::Bytes{1, 2})}})).code, bad);
    EXPECT_EQ(r.local("armory.foxhunter.lock", Value(Value::Map{{"addr", Value(int64_t{5})}})).code, bad);
    EXPECT_EQ(r.local("armory.foxhunter.lock", Value()).code, bad);
    EXPECT_EQ(r.local("armory.watchlist.add", Value(Value::Map{})).code, bad);  // no populated field
    EXPECT_EQ(r.local("armory.watchlist.add", Value(Value::Map{{"oui", Value(Value::Bytes{1, 2})}})).code, bad);
    EXPECT_EQ(r.local("armory.watchlist.add", Value(Value::Map{{"uuid", Value(int64_t{70000})}})).code, bad);
    EXPECT_EQ(r.local("armory.watchlist.add", Value(Value::Map{{"companyId", Value(int64_t{-5})}})).code, bad);
    EXPECT_EQ(r.local("armory.watchlist.add", Value(Value::Map{{"name", Value(int64_t{1})}})).code, bad);
    EXPECT_EQ(r.local("armory.watchlist.add", Value(Value::Map{{"name", Value(std::string(""))}})).code, bad);  // empty name = dead entry
    EXPECT_EQ(r.local("armory.watchlist.add", Value(Value::Map{{"tag", Value(std::string("t"))}})).code, bad);
    EXPECT_EQ(r.wl.size(), 0u);
    for (auto m : kAllModes) EXPECT_FALSE(r.svc.enabled(m));
}

TEST(ArmorySec, WatchlistAddIsBounded) {
    Rig r;
    int refused = 0;
    for (size_t i = 0; i < armory::Watchlist::kMaxEntries + 5; ++i) {
        const int code =
            r.local("armory.watchlist.add", Value(Value::Map{{"uuid", Value(static_cast<int64_t>(i))}})).code;
        if (code == ArmoryService::kWatchlistFull) ++refused;
    }
    EXPECT_EQ(refused, 5);
    EXPECT_EQ(r.local("armory.watchlist.add",
                      Value(Value::Map{{"uuid", Value(int64_t{1})}, {"tag", Value(std::string(500, 'x'))}}))
                  .code,
              400);
}
