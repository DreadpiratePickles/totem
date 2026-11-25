#include <gtest/gtest.h>

#include "core/wellness/fall_gait.hpp"

using namespace totem::wellness;

static SensorSample accel(int32_t mg, uint64_t t) {
    return SensorSample{SensorChannel::AccelMagMilliG, mg, t};
}

TEST(FallGait, DipImpactThenInactivityConfirmsFall) {
    FallGait g;
    g.onSample(accel(300, 0));     // free-fall dip
    g.onSample(accel(3000, 500));  // impact -> CANDIDATE, not yet a fall
    EXPECT_FALSE(g.fallDetected());
    g.onSample(accel(1000, 1000));  // lying still, but not enough time yet
    EXPECT_FALSE(g.fallDetected());
    g.onSample(accel(1020, 500 + FallGait::kConfirmMs));  // inactive for kConfirmMs past impact
    EXPECT_TRUE(g.fallDetected());
    g.clearFall();
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGait, PostImpactActivityCancelsFall) {
    FallGait g;
    g.onSample(accel(300, 0));
    g.onSample(accel(3000, 500));   // candidate
    g.onSample(accel(1800, 1000));  // |a - 1g| = 800 mg of motion -> they moved -> cancelled
    // Later inactivity does not resurrect the cancelled candidate.
    g.onSample(accel(1000, 500 + FallGait::kConfirmMs + 100));
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGait, DipAloneOrImpactAloneIsNotFall) {
    FallGait dip;
    dip.onSample(accel(300, 0));
    dip.onSample(accel(1000, 500));
    EXPECT_FALSE(dip.fallDetected());

    FallGait impact;
    impact.onSample(accel(3000, 500));
    EXPECT_FALSE(impact.fallDetected());
}

TEST(FallGait, ImpactAfterWindowIsNotFall) {
    FallGait g;
    g.onSample(accel(300, 0));
    g.onSample(accel(3000, FallGait::kImpactWindowMs + 1));
    EXPECT_FALSE(g.fallDetected());
    // The dip expired, so a later impact is still not a fall.
    g.onSample(accel(3000, FallGait::kImpactWindowMs + 100));
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGait, ImpactExactlyAtWindowEdgeConfirmsAfterInactivity) {
    FallGait g;
    g.onSample(accel(300, 0));
    g.onSample(accel(3000, FallGait::kImpactWindowMs));  // candidate at the window edge
    EXPECT_FALSE(g.fallDetected());
    g.onSample(accel(1000, FallGait::kImpactWindowMs + FallGait::kConfirmMs));
    EXPECT_TRUE(g.fallDetected());
}

TEST(FallGait, ImpactBeforeDipIsNotFall) {
    FallGait g;
    g.onSample(accel(3000, 0));
    g.onSample(accel(300, 500));
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGait, NonAccelSamplesIgnored) {
    FallGait g;
    g.onSample(SensorSample{SensorChannel::HeartRate, 300, 0});
    g.onSample(SensorSample{SensorChannel::HeartRate, 3000, 500});
    EXPECT_FALSE(g.fallDetected());
    EXPECT_EQ(g.steps(), 0u);
}

TEST(FallGait, CadenceFromPeaks) {
    FallGait g;
    // 20 steps, one every 500 ms: low then high within each period.
    for (int k = 0; k < 20; ++k) {
        g.onSample(accel(1000, static_cast<uint64_t>(k) * 500));
        g.onSample(accel(2000, static_cast<uint64_t>(k) * 500 + 250));
    }
    EXPECT_EQ(g.steps(), 20u);
    EXPECT_EQ(g.cadence(), 120);  // 20 steps in the 10 s window -> 120 steps/min
}

TEST(FallGait, SustainedHighIsOneStep) {
    FallGait g;
    g.onSample(accel(1000, 0));
    for (int i = 1; i <= 50; ++i) g.onSample(accel(2000, static_cast<uint64_t>(i) * 20));
    EXPECT_EQ(g.steps(), 1u);
}

TEST(FallGait, CadenceWindowExpires) {
    FallGait g;
    for (int k = 0; k < 5; ++k) {
        g.onSample(accel(1000, static_cast<uint64_t>(k) * 500));
        g.onSample(accel(2000, static_cast<uint64_t>(k) * 500 + 250));
    }
    EXPECT_GT(g.cadence(), 0);
    g.onSample(accel(1000, 60000));
    EXPECT_EQ(g.cadence(), 0);
    EXPECT_EQ(g.steps(), 5u);  // cumulative count is unaffected
}

// ---- W-1: monotonic safety, step hysteresis / refractory, no-free-fall path ----

TEST(FallGait, OutOfOrderSampleDoesNotUnderflowCadence) {
    FallGait g;
    for (int k = 0; k < 10; ++k) {
        g.onSample(accel(1000, 20000 + static_cast<uint64_t>(k) * 500));
        g.onSample(accel(2000, 20000 + static_cast<uint64_t>(k) * 500 + 250));
    }
    const int before = g.cadence();
    EXPECT_GT(before, 0);
    g.onSample(accel(1000, 5));  // a stale timestamp arrives late
    // Must not wrap lastT_ - t to ~2^64 (which would zero the cadence) nor move the clock back.
    EXPECT_EQ(g.cadence(), before);
}

TEST(FallGait, OutOfOrderSampleIsDropped) {
    FallGait g;
    g.onSample(accel(1000, 10000));
    g.onSample(accel(2000, 5000));  // older than the newest sample: dropped
    EXPECT_EQ(g.steps(), 0u);
}

TEST(FallGait, JitterAroundThresholdIsOneStep) {
    FallGait g;
    g.onSample(accel(1000, 0));
    const int32_t v[] = {1550, 1480, 1560, 1490, 1570, 1510};  // never reaches the release floor
    for (std::size_t i = 0; i < 6; ++i) g.onSample(accel(v[i], 300 + i * 100));
    EXPECT_EQ(g.steps(), 1u);
}

TEST(FallGait, CrossingsFasterThanMinStepIntervalAreOneStep) {
    FallGait g;
    g.onSample(accel(1000, 0));
    g.onSample(accel(2000, 100));  // step
    g.onSample(accel(1000, 150));  // fully released
    g.onSample(accel(2000, 200));  // 100 ms after the step: refractory, ignored
    EXPECT_EQ(g.steps(), 1u);
    g.onSample(accel(1000, 250));
    g.onSample(accel(2000, 100 + FallGait::kMinStepIntervalMs));  // far enough: counts
    EXPECT_EQ(g.steps(), 2u);
}

TEST(FallGait, StrongImpactWithoutFreeFallThenInactivityConfirms) {
    FallGait g;
    g.onSample(accel(1000, 0));
    g.onSample(accel(FallGait::kStrongImpactMilliG + 100, 500));  // no dip first
    EXPECT_FALSE(g.fallDetected());
    g.onSample(accel(1000, 1000));
    EXPECT_FALSE(g.fallDetected());
    g.onSample(accel(1010, 500 + FallGait::kConfirmMs));
    EXPECT_TRUE(g.fallDetected());
}

TEST(FallGait, StrongImpactWithoutFreeFallCancelledByMotion) {
    FallGait g;
    g.onSample(accel(FallGait::kStrongImpactMilliG + 100, 500));
    g.onSample(accel(1800, 1000));
    g.onSample(accel(1000, 500 + FallGait::kConfirmMs + 100));
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGait, OrdinaryKnockWithoutFreeFallNeverConfirms) {
    FallGait g;  // above kImpactMilliG but below kStrongImpactMilliG
    g.onSample(accel(1000, 0));
    g.onSample(accel(FallGait::kStrongImpactMilliG - 100, 500));
    g.onSample(accel(1000, 500 + FallGait::kConfirmMs));
    g.onSample(accel(1000, 500 + 2 * FallGait::kConfirmMs));
    EXPECT_FALSE(g.fallDetected());
    EXPECT_GT(FallGait::kStrongImpactMilliG, FallGait::kImpactMilliG);
}
