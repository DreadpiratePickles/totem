// Model-binding test for totem::ui::WellnessScreenModel. onEvent folds the wellness.* bus
// events -- the EXACT ferrum::Value::Map shapes WellnessService emits (see
// core/services/wellness_service.hpp) -- into one WellnessView. No LVGL / no display: keeps
// totem_tests LVGL-free.
#include <gtest/gtest.h>

#include <cstdint>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/services/wellness_service.hpp"
#include "core/ui/wellness_screen_model.hpp"
#include "core/wellness/sim_sensor_source.hpp"
#include "core/wellness/wellness_demo.hpp"

namespace {

using totem::ui::WellnessScreenModel;

ferrum::Value i64(int64_t v) { return ferrum::Value(v); }

// Payloads are byte-for-byte the Maps WellnessService::tick / onFall_ publish.
ferrum::Event vitalsEvent(int hr, int spo2, int resp, int rmssd, int skin) {
    return ferrum::Event{"wellness.vitals", ferrum::Value(ferrum::Value::Map{{"hr", i64(hr)},
                                                                              {"spo2", i64(spo2)},
                                                                              {"resp", i64(resp)},
                                                                              {"rmssd", i64(rmssd)},
                                                                              {"skinTempC", i64(skin)}})};
}
ferrum::Event readinessEvent(int score) {
    return ferrum::Event{"wellness.readiness", ferrum::Value(ferrum::Value::Map{{"score", i64(score)}})};
}
ferrum::Event illnessEvent(int score, int state) {
    return ferrum::Event{"wellness.illness",
                         ferrum::Value(ferrum::Value::Map{{"score", i64(score)}, {"state", i64(state)}})};
}
ferrum::Event strainEvent(int coreTempC, int psi) {
    return ferrum::Event{"wellness.strain", ferrum::Value(ferrum::Value::Map{
                                                {"coreTempC", i64(coreTempC)}, {"psi", i64(psi)}})};
}
ferrum::Event fallEvent(int mg) {
    return ferrum::Event{"wellness.fall", ferrum::Value(ferrum::Value::Map{{"accelMilliG", i64(mg)}})};
}

void subscribeAll(ferrum::Bus& bus, WellnessScreenModel& m) {
    for (const char* t : {"wellness.vitals", "wellness.readiness", "wellness.illness",
                          "wellness.strain", "wellness.fall"})
        bus.subscribe(t, [&m](const ferrum::Event& e) { m.onEvent(e); });
}

}  // namespace

TEST(WellnessScreenModel, BuildsViewFromBusEvents) {
    ferrum::Bus bus;
    WellnessScreenModel model;
    subscribeAll(bus, model);

    EXPECT_EQ(model.view().readiness, -1);  // warming up until told otherwise

    bus.publish(vitalsEvent(72, 98, 14, 42, 3650));
    bus.publish(readinessEvent(61));
    bus.publish(illnessEvent(40, 1));

    EXPECT_EQ(model.view().hr, 72);
    EXPECT_EQ(model.view().spo2, 98);
    EXPECT_EQ(model.view().resp, 14);
    EXPECT_EQ(model.view().rmssd, 42);
    EXPECT_EQ(model.view().skinTempC, 3650);
    EXPECT_EQ(model.view().readiness, 61);
    EXPECT_EQ(model.view().illnessScore, 40);
    EXPECT_EQ(model.view().illnessState, 1);
}

TEST(WellnessScreenModel, FoldsStrainAndFallAndClear) {
    WellnessScreenModel m;
    EXPECT_FALSE(m.view().fallActive);
    m.onEvent(strainEvent(3812, 57));
    EXPECT_EQ(m.view().coreTempC, 3812);
    EXPECT_EQ(m.view().psi, 57);
    m.onEvent(fallEvent(3000));
    EXPECT_TRUE(m.view().fallActive);
    m.clearFall();
    EXPECT_FALSE(m.view().fallActive);
}

TEST(WellnessScreenModel, WarmingUpReadinessIsMinusOne) {
    WellnessScreenModel m;
    m.onEvent(readinessEvent(80));
    m.onEvent(readinessEvent(-1));
    EXPECT_EQ(m.view().readiness, -1);
}

TEST(WellnessScreenModel, IgnoresMalformedEvents) {
    WellnessScreenModel m;
    m.onEvent(vitalsEvent(72, 98, 14, 42, 3650));
    m.onEvent(readinessEvent(61));
    const auto before = m.view();

    m.onEvent({"wellness.vitals", ferrum::Value(int64_t{5})});  // non-map
    m.onEvent({"wellness.vitals", ferrum::Value(ferrum::Value::Map{{"hr", i64(200)}})});  // missing keys
    m.onEvent({"wellness.readiness", ferrum::Value(ferrum::Value::Map{{"score", ferrum::Value("x")}})});
    m.onEvent({"wellness.illness", ferrum::Value(ferrum::Value::Map{{"score", i64(10)}, {"state", i64(9)}})});
    m.onEvent({"wellness.illness", ferrum::Value(ferrum::Value::Map{{"score", i64(10)}})});
    m.onEvent({"wellness.strain", ferrum::Value(ferrum::Value::Map{{"coreTempC", i64(1)}})});
    m.onEvent({"wellness.fall", ferrum::Value(ferrum::Value::Map{})});
    m.onEvent({"wellness.other", ferrum::Value(ferrum::Value::Map{{"score", i64(1)}})});

    EXPECT_EQ(m.view().hr, before.hr);
    EXPECT_EQ(m.view().readiness, 61);
    EXPECT_EQ(m.view().illnessState, 0);
    EXPECT_EQ(m.view().coreTempC, 0);
    EXPECT_FALSE(m.view().fallActive);
}

// End to end: the REAL WellnessService, driven by the sim demo scenarios, publishing onto a
// bus the model listens to. Proves producer and consumer agree on every key and unit.
namespace {
struct LiveRig {
    ferrum::Bus bus;
    totem::boards::SimBoard board;
    totem::ServiceContext ctx{bus, board};
    totem::wellness::SimSensorSource src;
    totem::WellnessService svc{src};
    totem::wellness::WellnessDemo demo{src};
    WellnessScreenModel model;

    LiveRig() {
        svc.start(ctx);
        subscribeAll(bus, model);
    }
    void run(totem::wellness::DemoScenario s) {
        demo.start(s, svc.baseline().ready());
        while (demo.step()) svc.tick(demo.now());
    }
};
}  // namespace

TEST(WellnessScreenModel, LiveServiceHealthyDemoDrivesView) {
    LiveRig r;
    r.run(totem::wellness::DemoScenario::Healthy);
    EXPECT_EQ(r.model.view().hr, 60);
    EXPECT_EQ(r.model.view().spo2, 98);
    EXPECT_EQ(r.model.view().skinTempC, 3650);
    EXPECT_GE(r.model.view().readiness, 0);  // baseline warmed
    EXPECT_EQ(r.model.view().illnessState, 0);
    EXPECT_FALSE(r.model.view().fallActive);
}

TEST(WellnessScreenModel, LiveServiceIllnessDemoTripsRadar) {
    LiveRig r;
    r.run(totem::wellness::DemoScenario::Illness);
    EXPECT_EQ(r.model.view().illnessState, 2);
    EXPECT_GT(r.model.view().illnessScore, 0);
}

TEST(WellnessScreenModel, LiveServiceHeatDemoRaisesStrain) {
    LiveRig r;
    r.run(totem::wellness::DemoScenario::Healthy);
    r.run(totem::wellness::DemoScenario::Heat);
    EXPECT_GT(r.model.view().coreTempC, 3700);  // centi-degC
    EXPECT_GT(r.model.view().psi, 0);
}

TEST(WellnessScreenModel, LiveServiceFallDemoRaisesBanner) {
    LiveRig r;
    r.run(totem::wellness::DemoScenario::Fall);
    EXPECT_TRUE(r.model.view().fallActive);
}
