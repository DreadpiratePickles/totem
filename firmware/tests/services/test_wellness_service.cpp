#include <gtest/gtest.h>

#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/services/wellness_service.hpp"
#include "core/wellness/sim_sensor_source.hpp"

namespace {
using namespace totem;
using wellness::SensorChannel;

// SimBoard wrapper that records every buzz() effect id, in order.
struct CountingBoard : hal::IBoard {
    boards::SimBoard inner;
    struct H final : hal::IHaptics {
        std::vector<uint8_t> buzzes;
        void buzz(uint8_t e) override { buzzes.push_back(e); }
    } h;
    hal::IClock& clock() override { return inner.clock(); }
    hal::IDisplay& display() override { return inner.display(); }
    hal::ITouch& touch() override { return inner.touch(); }
    hal::ICrown& crown() override { return inner.crown(); }
    hal::IHaptics& haptics() override { return h; }

    int count(uint8_t id) const {
        int n = 0;
        for (uint8_t b : h.buzzes) n += (b == id);
        return n;
    }
};

struct Rig {
    ferrum::Bus bus;
    CountingBoard board;
    ServiceContext ctx{bus, board};
    wellness::SimSensorSource src;
    WellnessService svc{src};
    std::vector<ferrum::Event> vitals, readiness, illness, strain, fall;

    Rig() {
        svc.start(ctx);
        bus.subscribe("wellness.vitals", [this](const ferrum::Event& e) { vitals.push_back(e); });
        bus.subscribe("wellness.readiness", [this](const ferrum::Event& e) { readiness.push_back(e); });
        bus.subscribe("wellness.illness", [this](const ferrum::Event& e) { illness.push_back(e); });
        bus.subscribe("wellness.strain", [this](const ferrum::Event& e) { strain.push_back(e); });
        bus.subscribe("wellness.fall", [this](const ferrum::Event& e) { fall.push_back(e); });
    }

    // One tick's worth of vitals at time t. rrLo/rrHi alternate so RMSSD = |rrHi - rrLo|.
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
};

int64_t intOf(const ferrum::Value& m, const char* k) { return m.get(k)->as<int64_t>(); }

}  // namespace

TEST(WellnessService, Name) {
    Rig r;
    EXPECT_STREQ(r.svc.name(), "wellness");
}

TEST(WellnessService, EmitsVitalsFromSamples) {
    Rig r;
    r.nominalAt(1000);
    r.svc.tick(1000);

    ASSERT_EQ(r.vitals.size(), 1u);
    const ferrum::Value& v = r.vitals[0].data;
    EXPECT_EQ(intOf(v, "hr"), 60);
    EXPECT_EQ(intOf(v, "spo2"), 98);
    EXPECT_EQ(intOf(v, "resp"), 14);
    EXPECT_EQ(intOf(v, "skinTempC"), 3650);
    ASSERT_NE(v.get("rmssd"), nullptr);  // present (0 until 5 RR intervals are in)
    EXPECT_EQ(intOf(v, "rmssd"), 0);
}

TEST(WellnessService, NoSamplesNoEvents) {
    Rig r;
    r.svc.tick(1000);
    EXPECT_TRUE(r.vitals.empty());
    EXPECT_TRUE(r.readiness.empty());
    EXPECT_TRUE(r.illness.empty());
    EXPECT_TRUE(r.strain.empty());
    EXPECT_TRUE(r.fall.empty());
    EXPECT_TRUE(r.board.h.buzzes.empty());
}

TEST(WellnessService, FallBuzzesDistinct) {
    Rig r;
    r.src.inject(SensorChannel::AccelMagMilliG, 300, 1000);   // free-fall dip
    r.src.inject(SensorChannel::AccelMagMilliG, 3000, 1500);  // impact -> candidate (not yet a fall)
    r.svc.tick(2000);
    EXPECT_EQ(r.fall.size(), 0u);  // v2: awaiting post-impact confirmation

    // Lying still through the confirmation window confirms the fall.
    const uint64_t confirmT = 1500 + totem::wellness::FallGait::kConfirmMs;
    for (uint64_t t = 2500; t < confirmT; t += 1000) r.src.inject(SensorChannel::AccelMagMilliG, 1000, t);
    r.svc.tick(confirmT - 100);
    EXPECT_EQ(r.fall.size(), 0u);  // still inside the confirmation window
    r.src.inject(SensorChannel::AccelMagMilliG, 1000, confirmT);
    r.svc.tick(confirmT + 100);
    ASSERT_EQ(r.fall.size(), 1u);
    EXPECT_EQ(intOf(r.fall[0].data, "accelMilliG"), 3000);  // the IMPACT peak, not the still sample
    EXPECT_EQ(r.board.count(WellnessService::kHapticFall), 1);
    EXPECT_NE(WellnessService::kHapticFall, WellnessService::kHapticIllness);

    // The latch is cleared: a later quiet tick does not re-emit.
    r.src.inject(SensorChannel::AccelMagMilliG, 1000, confirmT + 1000);
    r.svc.tick(confirmT + 2000);
    EXPECT_EQ(r.fall.size(), 1u);
    EXPECT_EQ(r.board.count(WellnessService::kHapticFall), 1);
}

TEST(WellnessService, IllnessElevatedBuzzesOncePerTransition) {
    Rig r;
    r.warm();
    ASSERT_TRUE(r.svc.baseline().ready());
    EXPECT_EQ(r.board.count(WellnessService::kHapticIllness), 0);

    // Adverse burst, far enough later that the old vitals windows have aged out.
    const uint64_t t0 = 1000000;
    for (int i = 0; i < 5; ++i) {
        r.adverseAt(t0 + static_cast<uint64_t>(i) * 1000);
        r.svc.tick(t0 + static_cast<uint64_t>(i) * 1000);
    }
    EXPECT_EQ(r.svc.illnessState(), wellness::IllnessState::Elevated);
    EXPECT_EQ(r.board.count(WellnessService::kHapticIllness), 1);  // once, not per tick
    ASSERT_FALSE(r.illness.empty());
    EXPECT_EQ(intOf(r.illness.back().data, "state"), 2);

    // Recover, then go adverse again: a second transition buzzes a second time.
    const uint64_t t1 = 2000000;
    for (int i = 0; i < 3; ++i) {
        r.nominalAt(t1 + static_cast<uint64_t>(i) * 1000);
        r.svc.tick(t1 + static_cast<uint64_t>(i) * 1000);
    }
    EXPECT_NE(r.svc.illnessState(), wellness::IllnessState::Elevated);
    const uint64_t t2 = 3000000;
    for (int i = 0; i < 3; ++i) {
        r.adverseAt(t2 + static_cast<uint64_t>(i) * 1000);
        r.svc.tick(t2 + static_cast<uint64_t>(i) * 1000);
    }
    EXPECT_EQ(r.board.count(WellnessService::kHapticIllness), 2);
    EXPECT_EQ(r.board.count(WellnessService::kHapticFall), 0);
}

TEST(WellnessService, RestingFlagGatesBaseline) {
    Rig r;
    for (int i = 0; i < 40; ++i) {
        const uint64_t t = 1000 + static_cast<uint64_t>(i) * 1000;
        r.nominalAt(t, 3000);  // high accel mean: moving, not resting
        r.svc.tick(t);
    }
    EXPECT_FALSE(r.svc.baseline().ready());

    // Same vitals at rest: the baseline now advances to ready.
    Rig rest;
    rest.warm(40);
    EXPECT_TRUE(rest.svc.baseline().ready());
}

TEST(WellnessService, ReadinessAndIllnessEventsOnChangeOnly) {
    Rig r;
    r.nominalAt(1000);
    r.svc.tick(1000);
    ASSERT_EQ(r.readiness.size(), 1u);
    EXPECT_EQ(intOf(r.readiness[0].data, "score"), -1);  // warming up
    ASSERT_EQ(r.illness.size(), 1u);
    EXPECT_EQ(intOf(r.illness[0].data, "score"), 0);
    EXPECT_EQ(intOf(r.illness[0].data, "state"), 0);

    r.nominalAt(2000);
    r.svc.tick(2000);  // nothing changed
    EXPECT_EQ(r.readiness.size(), 1u);
    EXPECT_EQ(r.illness.size(), 1u);
}

TEST(WellnessService, StrainDecimatedToOncePerMinute) {
    Rig r;
    r.nominalAt(1000);
    r.svc.tick(1000);
    ASSERT_EQ(r.strain.size(), 1u);
    const ferrum::Value& s = r.strain[0].data;
    EXPECT_NE(s.get("coreTempC"), nullptr);
    EXPECT_NE(s.get("psi"), nullptr);

    // Rising HR inside the 60 s decimation interval must not advance ECTemp.
    const double ct = r.svc.coreTempC();
    for (int i = 1; i <= 5; ++i) {
        r.vitalsAt(1000 + static_cast<uint64_t>(i) * 1000, 150, 3650, 14, 800, 840, 1000);
        r.svc.tick(1000 + static_cast<uint64_t>(i) * 1000);
    }
    EXPECT_EQ(r.svc.coreTempC(), ct);
    EXPECT_EQ(r.strain.size(), 1u);

    // After >= 60 s since the last update a new HR observation is fed in.
    r.vitalsAt(62000, 150, 3650, 14, 800, 840, 1000);
    r.svc.tick(62000);
    EXPECT_GT(r.svc.coreTempC(), ct);
    EXPECT_EQ(r.strain.size(), 2u);
}

TEST(WellnessService, ResetBaselineReturnsToWarmingUp) {
    Rig r;
    r.warm();
    ASSERT_TRUE(r.svc.baseline().ready());
    r.svc.resetBaseline();
    EXPECT_FALSE(r.svc.baseline().ready());
    EXPECT_EQ(r.svc.readiness(), -1);
}

TEST(WellnessService, StaleHrDecaysIllnessAndReadiness) {
    Rig r;
    r.warm();
    ASSERT_TRUE(r.svc.baseline().ready());

    const uint64_t t0 = 1000000;
    for (int i = 0; i < 3; ++i) {
        r.adverseAt(t0 + static_cast<uint64_t>(i) * 1000);
        r.svc.tick(t0 + static_cast<uint64_t>(i) * 1000);
    }
    ASSERT_EQ(r.svc.illnessState(), wellness::IllnessState::Elevated);
    ASSERT_FALSE(r.illness.empty());
    EXPECT_EQ(intOf(r.illness.back().data, "state"), 2);
    EXPECT_EQ(r.board.count(WellnessService::kHapticIllness), 1);
    const size_t illnessEvents = r.illness.size();
    const size_t readinessEvents = r.readiness.size();
    const size_t vitalsEvents = r.vitals.size();

    // No HR samples; inside the stale window nothing churns.
    r.svc.tick(t0 + 2000 + WellnessService::kHrStaleMs - 1);
    EXPECT_EQ(r.illness.size(), illnessEvents);
    EXPECT_EQ(r.svc.illnessState(), wellness::IllnessState::Elevated);

    // Past the stale window: decay to Normal / warming-up, published on change, no buzz, no vitals.
    r.svc.tick(t0 + 2000 + WellnessService::kHrStaleMs);
    EXPECT_EQ(r.svc.illnessState(), wellness::IllnessState::Normal);
    EXPECT_EQ(r.svc.readiness(), -1);
    ASSERT_EQ(r.illness.size(), illnessEvents + 1);
    EXPECT_EQ(intOf(r.illness.back().data, "state"), 0);
    EXPECT_EQ(intOf(r.illness.back().data, "score"), 0);
    ASSERT_EQ(r.readiness.size(), readinessEvents + 1);
    EXPECT_EQ(intOf(r.readiness.back().data, "score"), -1);
    EXPECT_EQ(r.vitals.size(), vitalsEvents);
    EXPECT_EQ(r.board.count(WellnessService::kHapticIllness), 1);

    // Further stale ticks do not re-emit.
    r.svc.tick(t0 + 3000 + WellnessService::kHrStaleMs);
    EXPECT_EQ(r.illness.size(), illnessEvents + 1);

    // A genuine return to Elevated buzzes again (transition re-armed).
    const uint64_t t1 = 3000000;
    for (int i = 0; i < 3; ++i) {
        r.adverseAt(t1 + static_cast<uint64_t>(i) * 1000);
        r.svc.tick(t1 + static_cast<uint64_t>(i) * 1000);
    }
    EXPECT_EQ(r.svc.illnessState(), wellness::IllnessState::Elevated);
    EXPECT_EQ(r.board.count(WellnessService::kHapticIllness), 2);
}

// ---- W-4: the service feeds one resting summary per night into the nightly trend ----

TEST(WellnessService, NightlyTrendLearnsOneSummaryPerNight) {
    Rig r;
    // Six "nights" (day buckets of the sample clock), 12 resting ticks each.
    for (uint64_t d = 0; d < 6; ++d) {
        for (uint64_t i = 0; i < 12; ++i) {
            const uint64_t t = d * WellnessService::kNightMs + (i + 1) * 1000;
            r.nominalAt(t);
            r.svc.tick(t);
        }
    }
    // Nights 0..4 have closed (night 5 is still open): one baseline update per night, not per tick.
    EXPECT_EQ(r.svc.nightlyTrend().baseline().nights(), 5);
    EXPECT_TRUE(r.svc.nightlyTrend().baseline().ready());
    EXPECT_NEAR(r.svc.nightlyTrend().baseline().mean(wellness::NightChannel::Hr), 60.0, 1e-9);
    EXPECT_FALSE(r.svc.nightlyTrend().alarm());

    r.svc.resetBaseline();
    EXPECT_EQ(r.svc.nightlyTrend().baseline().nights(), 0);
}

// ---- Adversarial review (H1, H2, L5) ----

namespace {
// One night of resting ticks at 1 Hz. rrJitter alternates around 60000 / hr so RMSSD = 2 * rrJitter.
void restingNight(Rig& r, uint64_t day, int hr, int rrJitter, int temp, int resp, int ticks = 40) {
    for (int i = 1; i <= ticks; ++i) {
        const uint64_t t = day * WellnessService::kNightMs + static_cast<uint64_t>(i) * 1000;
        r.src.inject(SensorChannel::HeartRate, hr, t);
        r.src.inject(SensorChannel::RrInterval, 60000 / hr + (i % 2 ? rrJitter : -rrJitter), t);
        r.src.inject(SensorChannel::SkinTempC, temp, t);
        r.src.inject(SensorChannel::Respiration, resp, t);
        r.src.inject(SensorChannel::AccelMagMilliG, 1000, t);
        r.svc.tick(t);
    }
}
void normalNight(Rig& r, uint64_t day) { restingNight(r, day, 60, 20, 3450, 14); }
void illNight(Rig& r, uint64_t day) { restingNight(r, day, 75, 5, 3550, 19); }
}  // namespace

// H1: the freeze must engage in the running service, not only when a test hands it a state.
TEST(WellnessServiceNights, IllNightsAreNotLearnedByTheNightlyBaseline) {
    Rig r;
    for (uint64_t d = 0; d < 7; ++d) normalNight(r, d);
    illNight(r, 7);  // its first tick closes normal night 6
    EXPECT_EQ(r.svc.nightlyTrend().baseline().nights(), 7);
    EXPECT_FALSE(r.svc.nightlyTrend().frozen());
    for (uint64_t d = 8; d < 14; ++d) {
        illNight(r, d);  // closes ill night d - 1
        EXPECT_TRUE(r.svc.nightlyTrend().frozen()) << "ill night " << d - 1;
    }
    normalNight(r, 14);  // closes ill night 13
    EXPECT_TRUE(r.svc.nightlyTrend().frozen());
    EXPECT_EQ(r.svc.nightlyTrend().freezeNights(), 7);
    EXPECT_EQ(r.svc.nightlyTrend().baseline().nights(), 7);
    EXPECT_NEAR(r.svc.nightlyTrend().baseline().mean(wellness::NightChannel::Hr), 60.0, 0.01);
    EXPECT_TRUE(r.svc.nightlyTrend().alarm());

    normalNight(r, 15);  // closes the recovered night 14: learning resumes
    EXPECT_FALSE(r.svc.nightlyTrend().frozen());
    EXPECT_EQ(r.svc.nightlyTrend().baseline().nights(), 8);
}

// H2: one far-future timestamp on any channel leaves the service fully working.
TEST(WellnessServiceTime, OneFutureTimestampOnAnyChannelChangesNothing) {
    for (SensorChannel c : {SensorChannel::HeartRate, SensorChannel::SkinTempC, SensorChannel::AccelMagMilliG,
                            SensorChannel::RrInterval, SensorChannel::AmbientTempC}) {
        for (uint64_t bad : {UINT64_MAX, WellnessService::kNightMs + 1000 + WellnessService::kMaxSampleLeadMs + 1}) {
            Rig r;
            normalNight(r, 0);
            r.src.inject(c, 3000, bad);
            normalNight(r, 1);
            normalNight(r, 2);
            EXPECT_EQ(r.svc.snapshot().hr, 60);
            EXPECT_EQ(r.svc.snapshot().skinTempC, 3450);
            EXPECT_EQ(r.svc.nightlyTrend().baseline().nights(), 2);
            EXPECT_NEAR(r.svc.nightlyTrend().baseline().mean(wellness::NightChannel::SkinTemp), 3450.0, 0.01);
            EXPECT_TRUE(r.svc.baseline().ready());
        }
    }
}

TEST(WellnessServiceTime, SampleAtTheLeadLimitIsAccepted) {
    Rig r;
    r.src.inject(SensorChannel::HeartRate, 60, 1000 + WellnessService::kMaxSampleLeadMs);
    r.svc.tick(1000);
    EXPECT_EQ(r.svc.snapshot().hr, 60);
    Rig over;
    over.src.inject(SensorChannel::HeartRate, 60, 1001 + WellnessService::kMaxSampleLeadMs);
    over.svc.tick(1000);
    EXPECT_EQ(over.svc.snapshot().hr, 0);
}

// Scattered bad timestamps never add up to a run, however many there are.
TEST(WellnessServiceTime, ScatteredFutureTimestampsAreNeverBelieved) {
    Rig r;
    for (int i = 1; i <= 40; ++i) {
        const uint64_t t = static_cast<uint64_t>(i) * 1000;
        r.src.inject(SensorChannel::HeartRate, 200, t + 10 * WellnessService::kMaxSampleLeadMs);
        r.nominalAt(t);
        r.svc.tick(t);
        EXPECT_EQ(r.svc.snapshot().hr, 60) << i;
    }
}

// Not a wedge the other way: a sensor clock that really runs ahead is believed after a bounded run.
TEST(WellnessServiceTime, PersistentlyOffsetSensorClockIsAcceptedAfterTheRun) {
    Rig r;
    const uint64_t offset = 10 * WellnessService::kMaxSampleLeadMs;
    for (int i = 1; i <= 40; ++i) {
        const uint64_t t = static_cast<uint64_t>(i) * 1000;
        r.nominalAt(t + offset);
        r.svc.tick(t);
    }
    EXPECT_EQ(r.svc.snapshot().hr, 60);
    EXPECT_TRUE(r.svc.baseline().ready());
}

// Even a whole run of future timestamps (so that they are believed) is recovered from.
TEST(WellnessServiceTime, RunOfFutureTimestampsIsRecoveredFrom) {
    Rig r;
    normalNight(r, 0);
    const uint64_t bad = 400 * WellnessService::kNightMs;
    for (int i = 0; i < 2 * static_cast<int>(wellness::VitalsWindow::kResyncSamples); ++i) {
        r.src.inject(SensorChannel::HeartRate, 200, bad);
        r.src.inject(SensorChannel::SkinTempC, 9000, bad);
        r.src.inject(SensorChannel::AccelMagMilliG, 3000, bad);
    }
    const uint64_t t0 = WellnessService::kNightMs + 500;
    r.svc.tick(t0);
    for (uint64_t d = 1; d < 4; ++d) normalNight(r, d);
    EXPECT_EQ(r.svc.snapshot().hr, 60);
    EXPECT_EQ(r.svc.snapshot().skinTempC, 3450);
    // Nights 0 (closed by the bad run), 1 and 2 are all learned; the bad night is not.
    EXPECT_EQ(r.svc.nightlyTrend().baseline().nights(), 3);
    EXPECT_NEAR(r.svc.nightlyTrend().baseline().mean(wellness::NightChannel::Hr), 60.0, 0.5);

    // Resting detection runs on the recovered clock as well: warm a fresh baseline.
    r.svc.resetBaseline();
    normalNight(r, 4);
    EXPECT_TRUE(r.svc.baseline().ready());
    // And so does fall detection.
    const uint64_t f = 5 * WellnessService::kNightMs;
    for (int i = 0; i < 20; ++i) r.src.inject(SensorChannel::AccelMagMilliG, 1000, f + static_cast<uint64_t>(i) * 100);
    r.src.inject(SensorChannel::AccelMagMilliG, 300, f + 2000);
    r.src.inject(SensorChannel::AccelMagMilliG, 3000, f + 2300);
    for (int i = 0; i < 60; ++i) r.src.inject(SensorChannel::AccelMagMilliG, 1000, f + 2400 + static_cast<uint64_t>(i) * 100);
    r.svc.tick(f + 9000);
    EXPECT_EQ(r.fall.size(), 1u);
}

TEST(WellnessServiceTime, LateSkinSampleDoesNotReplaceANewerOne) {
    Rig r;
    r.src.inject(SensorChannel::HeartRate, 60, 100000);
    r.src.inject(SensorChannel::SkinTempC, 3650, 100000);
    r.src.inject(SensorChannel::SkinTempC, 3000, 90000);
    r.svc.tick(100000);
    EXPECT_EQ(r.svc.snapshot().skinTempC, 3650);
}

// L5: the resting window evicts by time; a frozen clock must not grow it or pin old motion in it.
TEST(WellnessServiceTime, FrozenAccelClockIsCappedByCount) {
    Rig r;
    const uint64_t t = 50000;
    for (std::size_t i = 0; i < WellnessService::kMaxAccelPoints; ++i) r.src.inject(SensorChannel::AccelMagMilliG, 3000, t);
    for (int i = 0; i < 25; ++i) {
        r.src.inject(SensorChannel::HeartRate, 60, t);
        r.svc.tick(t + static_cast<uint64_t>(i) * 1000);
    }
    EXPECT_FALSE(r.svc.baseline().ready());  // moving
    for (std::size_t i = 0; i < WellnessService::kMaxAccelPoints; ++i) r.src.inject(SensorChannel::AccelMagMilliG, 1000, t);
    for (int i = 0; i < 25; ++i) {
        r.src.inject(SensorChannel::HeartRate, 60, t);
        r.svc.tick(t + 30000 + static_cast<uint64_t>(i) * 1000);
    }
    EXPECT_TRUE(r.svc.baseline().ready());  // the old motion was dropped
}
