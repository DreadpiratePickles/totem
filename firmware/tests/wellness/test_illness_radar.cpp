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

// ---- W-4: nightly CuSum trend and bounded baseline freeze ----

namespace {
NightSummary nightOf(uint32_t id, int hr, int hrv = 40, int temp = 3650, int resp = 14) {
    NightSummary s;
    s.nightId = id;
    s.samples = 100;
    s.hr = hr;
    s.hrv = hrv;
    s.skinTempC = temp;
    s.respiration = resp;
    return s;
}
IllnessTrend warmTrend(int nights = 7) {
    IllnessTrend t;
    for (int i = 0; i < nights; ++i) t.onNight(nightOf(i, 60), IllnessState::Normal);
    return t;
}
}  // namespace

TEST(IllnessTrend, QuietBeforeBaselineReady) {
    IllnessTrend t;
    for (int i = 0; i < NightlyBaseline::kMinNights - 1; ++i)
        t.onNight(nightOf(i, 90), IllnessState::Normal);
    EXPECT_EQ(t.cusum(NightChannel::Hr), 0.0);
    EXPECT_FALSE(t.alarm());
}

TEST(IllnessTrend, CusumAccumulatesAdverseNightsAndAlarms) {
    auto t = warmTrend();
    EXPECT_FALSE(t.alarm());
    t.onNight(nightOf(10, 70), IllnessState::Normal);  // z = 10 / 3.333 = 3.0 -> S = 2.5
    EXPECT_NEAR(t.cusum(NightChannel::Hr), 3.0 - IllnessTrend::kSlack, 1e-9);
    EXPECT_FALSE(t.alarm());
    t.onNight(nightOf(11, 70), IllnessState::Normal);  // another adverse night
    EXPECT_TRUE(t.alarm());
    EXPECT_GE(t.cusum(NightChannel::Hr), IllnessTrend::kAlarmH);
}

TEST(IllnessTrend, CusumIsOneSidedAndDecaysToZero) {
    auto t = warmTrend();
    t.onNight(nightOf(10, 70), IllnessState::Normal);
    EXPECT_GT(t.cusum(NightChannel::Hr), 0.0);
    // Favourable nights (lower HR) only ever pull the sum down to the floor of 0, never below it.
    for (int i = 0; i < 6; ++i) t.onNight(nightOf(11 + i, 45), IllnessState::Normal);
    EXPECT_EQ(t.cusum(NightChannel::Hr), 0.0);
}

TEST(IllnessTrend, BaselineFrozenWhileIllnessNotNormal) {
    auto frozen = warmTrend();
    auto control = warmTrend();
    for (int i = 0; i < 5; ++i) {
        frozen.onNight(nightOf(10 + i, 80), IllnessState::Elevated);
        control.onNight(nightOf(10 + i, 80), IllnessState::Normal);
    }
    EXPECT_TRUE(frozen.frozen());
    EXPECT_EQ(frozen.freezeNights(), 5);
    EXPECT_NEAR(frozen.baseline().mean(NightChannel::Hr), 60.0, 1e-9);  // illness did not become normal
    EXPECT_EQ(frozen.baseline().nights(), 7);
    EXPECT_GT(control.baseline().mean(NightChannel::Hr), 70.0);  // unfrozen control drifted
    EXPECT_TRUE(frozen.alarm());  // CuSum kept accumulating during the freeze
    EXPECT_GT(frozen.cusum(NightChannel::Hr), control.cusum(NightChannel::Hr));
}

TEST(IllnessTrend, FreezeIsBoundedAndResumesLearning) {
    auto t = warmTrend();
    for (int i = 0; i < IllnessTrend::kMaxFreezeNights; ++i)
        t.onNight(nightOf(10 + i, 80), IllnessState::Watch);
    EXPECT_EQ(t.freezeNights(), IllnessTrend::kMaxFreezeNights);
    EXPECT_NEAR(t.baseline().mean(NightChannel::Hr), 60.0, 1e-9);
    t.onNight(nightOf(100, 80), IllnessState::Watch);  // freeze budget spent: learning resumes
    EXPECT_FALSE(t.frozen());
    EXPECT_GT(t.baseline().mean(NightChannel::Hr), 60.0);
}

TEST(IllnessTrend, NormalNightResetsFreezeBudget) {
    auto t = warmTrend();
    for (int i = 0; i < 3; ++i) t.onNight(nightOf(10 + i, 62), IllnessState::Watch);
    EXPECT_EQ(t.freezeNights(), 3);
    t.onNight(nightOf(20, 60), IllnessState::Normal);
    EXPECT_EQ(t.freezeNights(), 0);
    EXPECT_FALSE(t.frozen());
}
