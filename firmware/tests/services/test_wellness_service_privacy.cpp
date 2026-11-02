#include <gtest/gtest.h>

#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/services/wellness_service.hpp"
#include "core/wellness/sim_sensor_source.hpp"

namespace {
using namespace totem;
using ferrum::Command;
using ferrum::Source;
using ferrum::Tier;
using ferrum::Value;
using wellness::SensorChannel;

struct Rig {
    ferrum::Bus bus;
    boards::SimBoard board;
    ServiceContext ctx{bus, board};
    wellness::SimSensorSource src;
    WellnessService svc{src};

    Rig() { svc.start(ctx); }

    void vitalsAt(uint64_t t, int hr, int temp, int resp, int rrLo, int rrHi, int accel) {
        src.inject(SensorChannel::HeartRate, hr, t);
        src.inject(SensorChannel::Spo2, 98, t);
        src.inject(SensorChannel::Respiration, resp, t);
        src.inject(SensorChannel::SkinTempC, temp, t);
        src.inject(SensorChannel::RrInterval, rrLo, t);
        src.inject(SensorChannel::RrInterval, rrHi, t);
        src.inject(SensorChannel::AccelMagMilliG, accel, t);
    }
    void nominalAt(uint64_t t, int accel = 1000) { vitalsAt(t, 60, 3650, 14, 800, 840, accel); }
    void adverseAt(uint64_t t, int accel = 1600) { vitalsAt(t, 80, 3750, 24, 800, 810, accel); }

    void warm(int n = 25) {
        for (int i = 0; i < n; ++i) {
            nominalAt(1000 + static_cast<uint64_t>(i) * 1000);
            svc.tick(1000 + static_cast<uint64_t>(i) * 1000);
        }
    }

    ferrum::CommandResult send(const char* action, Tier tier, Source from, Value args = Value(Value::Map{})) {
        return bus.dispatch(Command{action, std::move(args), tier, 1, from});
    }
};

}  // namespace

TEST(WellnessPriv, SnapshotReturnsData) {
    Rig r;
    r.warm();
    auto res = r.send("wellness.snapshot", Tier::T1, Source::Local);
    ASSERT_EQ(res.code, 0);
    ASSERT_TRUE(res.data.is<Value::Map>());
    for (const char* k : {"hr", "spo2", "resp", "rmssd", "readiness", "illnessScore", "illnessState",
                          "coreTempC", "psi"})
        EXPECT_NE(res.data.get(k), nullptr) << k;
    EXPECT_EQ(res.data.get("hr")->as<int64_t>(), 60);
    EXPECT_EQ(res.data.get("spo2")->as<int64_t>(), 98);
    EXPECT_GE(res.data.get("readiness")->as<int64_t>(), 0);  // baseline warmed
}

TEST(WellnessPriv, SnapshotIsReadableExternallyButBadArgsRejected) {
    Rig r;
    r.warm();
    // T1 read: allowed even from External.
    EXPECT_EQ(r.send("wellness.snapshot", Tier::T1, Source::External).code, 0);
    // Defensive decode: garbage args => defined 400, never a crash, no data.
    for (Value bad : {Value("junk"), Value(int64_t{7}), Value(Value::Bytes{1, 2}), Value(Value::Array{}),
                      Value(Value::Map{{"x", Value(int64_t{1})}})}) {
        auto res = r.send("wellness.snapshot", Tier::T1, Source::Local, bad);
        EXPECT_EQ(res.code, WellnessService::kBadArgs);
        EXPECT_TRUE(res.data.is<Value::Null>());
    }
    // Null args are fine.
    EXPECT_EQ(r.send("wellness.snapshot", Tier::T1, Source::Local, Value()).code, 0);
}

TEST(WellnessPriv, BaselineResetIsT2) {
    Rig r;
    r.warm();
    ASSERT_TRUE(r.svc.baseline().ready());
    ASSERT_GE(r.svc.readiness(), 0);

    // External is refused (403) and changes nothing.
    EXPECT_EQ(r.send("wellness.baseline.reset", Tier::T2, Source::External).code, 403);
    EXPECT_TRUE(r.svc.baseline().ready());

    // A caller claiming a LOWER tier cannot dodge the registered T2 requirement.
    EXPECT_EQ(r.send("wellness.baseline.reset", Tier::T1, Source::External).code, 403);
    EXPECT_TRUE(r.svc.baseline().ready());

    // Local T2 works: baseline no longer ready, snapshot shows the warming-up sentinel.
    EXPECT_EQ(r.send("wellness.baseline.reset", Tier::T2, Source::Local).code, 0);
    EXPECT_FALSE(r.svc.baseline().ready());
    auto snap = r.send("wellness.snapshot", Tier::T1, Source::Local);
    ASSERT_EQ(snap.code, 0);
    EXPECT_EQ(snap.data.get("readiness")->as<int64_t>(), wellness::ReadinessScore::kWarmingUp);
}

TEST(WellnessPriv, BaselineResetRejectsBadArgs) {
    Rig r;
    r.warm();
    auto res = r.send("wellness.baseline.reset", Tier::T2, Source::Local, Value("junk"));
    EXPECT_EQ(res.code, WellnessService::kBadArgs);
    EXPECT_TRUE(r.svc.baseline().ready());  // untouched
}

TEST(WellnessPriv, ExportIsTier3) {
    Rig r;
    r.warm();
    const auto snap = r.send("wellness.snapshot", Tier::T1, Source::Local);
    ASSERT_EQ(snap.code, 0);

    for (Source s : {Source::External, Source::Local}) {
        auto res = r.send("wellness.export", Tier::T3, s);
        EXPECT_EQ(res.code, 202);  // challenge required, NOT executed
        EXPECT_TRUE(res.data.is<Value::Null>());
        EXPECT_FALSE(res.data == snap.data);
    }
    // Claiming a lower tier does not help: the registered T3 wins.
    auto low = r.send("wellness.export", Tier::T0, Source::External);
    EXPECT_EQ(low.code, 202);
    EXPECT_TRUE(low.data.is<Value::Null>());
}

TEST(WellnessPriv, SampleNeverDispatches) {
    Rig r;
    // Bus spy: re-register every wellness command with a handler that fails the test if it is
    // ever invoked (registered at T0 so the gate would let it through), then drive the service.
    int dispatched = 0;
    for (const char* a : {"wellness.snapshot", "wellness.baseline.reset", "wellness.export"})
        r.bus.registerHandler(a, Tier::T0, [&](const Command&) {
            ++dispatched;
            ADD_FAILURE() << "command dispatched from a polled sample";
            return ferrum::CommandResult{};
        });
    int events = 0;
    for (const char* t : {"wellness.vitals", "wellness.readiness", "wellness.illness", "wellness.strain",
                          "wellness.fall"})
        r.bus.subscribe(t, [&](const ferrum::Event&) { ++events; });

    r.warm();
    // Drive illness up and trigger a fall.
    for (int i = 0; i < 40; ++i) {
        const uint64_t t = 100000 + static_cast<uint64_t>(i) * 1000;
        r.adverseAt(t);
        r.svc.tick(t);
    }
    r.src.inject(SensorChannel::AccelMagMilliG, 9000, 200000);
    r.src.inject(SensorChannel::AccelMagMilliG, 9000, 200010);
    r.svc.tick(200000);
    r.svc.tick(201000);

    EXPECT_GT(events, 0);      // events did fire
    EXPECT_EQ(dispatched, 0);  // ...but no command ever dispatched
}
