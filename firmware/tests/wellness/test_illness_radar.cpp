#include <gtest/gtest.h>

#include <optional>

#include "core/wellness/baseline.hpp"
#include "core/wellness/illness_radar.hpp"

using namespace totem::wellness;

namespace {
PersonalBaseline readyBaseline() {
    PersonalBaseline b;
    for (int i = 0; i < PersonalBaseline::kWarmup; ++i) b.update(true, 60, 40, 3650, 14);
    return b;
}
}  // namespace

TEST(IllnessRadar, NominalIsZeroNormal) {
    auto bl = readyBaseline();
    IllnessRadar r;
    r.update(bl, 60, 40, 3650, 14);
    EXPECT_EQ(r.score(), 0);
    EXPECT_EQ(r.state(), IllnessState::Normal);
}

TEST(IllnessRadar, EachSignalRaisesScore) {
    auto bl = readyBaseline();
    IllnessRadar r;

    r.update(bl, 70, 40, 3650, 14);  // HR +10
    EXPECT_EQ(r.score(), 25);
    EXPECT_GE(r.state(), IllnessState::Watch);

    r.update(bl, 60, 40, 3710, 14);  // temp +60
    EXPECT_EQ(r.score(), 25);
    EXPECT_GE(r.state(), IllnessState::Watch);

    r.update(bl, 60, 24, 3650, 14);  // HRV -40%
    EXPECT_EQ(r.score(), 25);
    EXPECT_GE(r.state(), IllnessState::Watch);

    r.update(bl, 60, 40, 3650, 20);  // resp +6
    EXPECT_EQ(r.score(), 25);
    EXPECT_GE(r.state(), IllnessState::Watch);
}

TEST(IllnessRadar, HalfwayThresholdsGiveHalfContribution) {
    auto bl = readyBaseline();
    IllnessRadar r;
    r.update(bl, 65, 40, 3650, 14);  // HR +5 -> 0.5 -> 12.5 -> 13
    EXPECT_EQ(r.score(), 13);
    r.update(bl, 60, 32, 3650, 14);  // HRV -20% -> 0.5
    EXPECT_EQ(r.score(), 13);
    r.update(bl, 60, 40, 3680, 14);  // temp +30 -> 0.5
    EXPECT_EQ(r.score(), 13);
    r.update(bl, 60, 40, 3650, 17);  // resp +3 -> 0.5
    EXPECT_EQ(r.score(), 13);
    EXPECT_EQ(r.state(), IllnessState::Normal);
}

TEST(IllnessRadar, FavourableDirectionIsZeroAndClampsAtOne) {
    auto bl = readyBaseline();
    IllnessRadar r;
    r.update(bl, 50, 80, 3500, 8);  // all better than baseline
    EXPECT_EQ(r.score(), 0);
    r.update(bl, 200, 40, 3650, 14);  // HR far beyond full -> clamped at 1.0
    EXPECT_EQ(r.score(), 25);
}

TEST(IllnessRadar, BaselineNotReadyIsNormal) {
    PersonalBaseline fresh;
    IllnessRadar r;
    r.update(fresh, 90, 10, 3900, 30);
    EXPECT_EQ(r.score(), 0);
    EXPECT_EQ(r.state(), IllnessState::Normal);

    // Seeded but not warmed up is still not ready.
    fresh.update(true, 60, 40, 3650, 14);
    r.update(fresh, 90, 10, 3900, 30);
    EXPECT_EQ(r.score(), 0);
    EXPECT_EQ(r.state(), IllnessState::Normal);
}

TEST(IllnessRadar, UnreadyAfterElevatedResetsScore) {
    auto bl = readyBaseline();
    IllnessRadar r;
    r.update(bl, 70, 24, 3710, 20);
    EXPECT_EQ(r.state(), IllnessState::Elevated);
    bl.reset();
    r.update(bl, 70, 24, 3710, 20);
    EXPECT_EQ(r.score(), 0);
    EXPECT_EQ(r.state(), IllnessState::Normal);
}

TEST(IllnessRadar, AllSignalsAdverseElevated) {
    auto bl = readyBaseline();
    IllnessRadar r;
    r.update(bl, 70, 24, 3710, 20);
    EXPECT_EQ(r.score(), 100);
    EXPECT_EQ(r.state(), IllnessState::Elevated);
}

TEST(IllnessRadar, TwoSignalsReachWatchThreeReachElevated) {
    auto bl = readyBaseline();
    IllnessRadar r;
    r.update(bl, 70, 24, 3650, 14);  // 2 full -> 50
    EXPECT_EQ(r.score(), 50);
    EXPECT_EQ(r.state(), IllnessState::Watch);
    r.update(bl, 70, 24, 3710, 14);  // 3 full -> 75
    EXPECT_EQ(r.score(), 75);
    EXPECT_EQ(r.state(), IllnessState::Elevated);
}

TEST(IllnessRadar, ZeroBaselineHrvDoesNotDivideByZero) {
    PersonalBaseline b;
    for (int i = 0; i < PersonalBaseline::kWarmup; ++i) b.update(true, 60, 0, 3650, 14);
    ASSERT_TRUE(b.ready());
    ASSERT_EQ(b.hrv(), 0);
    IllnessRadar r;
    r.update(b, 60, 0, 3650, 14);
    EXPECT_EQ(r.score(), 0);
    r.update(b, 70, 30, 3650, 14);  // only HR contributes
    EXPECT_EQ(r.score(), 25);
}

TEST(IllnessRadar, UnseededChannelContributesZero) {
    PersonalBaseline b;  // HRV sensor always absent
    for (int i = 0; i < PersonalBaseline::kWarmup; ++i)
        b.update(true, 60, std::nullopt, 3650, 14);
    ASSERT_TRUE(b.ready());
    ASSERT_EQ(b.hrv(), PersonalBaseline::kNotReady);
    IllnessRadar r;
    r.update(b, 60, 5, 3650, 14);
    EXPECT_EQ(r.score(), 0);
}

// A HIGH-variability baseline (real HR SD above the floor) makes the same absolute HR rise LESS
// alarming than it is for a flat baseline -- the SOTA improvement over fixed thresholds. (A flat
// baseline, SD 0, still reproduces the old +10 bpm -> 25 exactly, which every test above pins.)
TEST(IllnessRadar, HighVariabilityBaselineIsMoreTolerant) {
    PersonalBaseline varied;
    for (int i = 0; i < 120; ++i) varied.update(true, (i % 2 == 0) ? 55 : 65, 40, 3650, 14);
    ASSERT_TRUE(varied.ready());
    ASSERT_GT(varied.restingHrSd(), IllnessRadar::kFloorHr);  // real SD exceeds the floor

    IllnessRadar rVaried;
    rVaried.update(varied, varied.restingHr() + 10, 40, 3650, 14);  // +10 bpm

    IllnessRadar rFlat;
    auto flat = readyBaseline();
    rFlat.update(flat, flat.restingHr() + 10, 40, 3650, 14);  // +10 bpm, flat baseline -> z=3 -> 25

    EXPECT_EQ(rFlat.score(), 25);
    EXPECT_LT(rVaried.score(), rFlat.score());  // adaptive: high variability -> lower alarm
    EXPECT_GT(rVaried.score(), 0);
}
