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
