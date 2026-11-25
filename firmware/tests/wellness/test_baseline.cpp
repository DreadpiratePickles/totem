#include <gtest/gtest.h>

#include "core/wellness/baseline.hpp"

using namespace totem::wellness;

TEST(Baseline, WarmupGate) {
    PersonalBaseline b;
    EXPECT_FALSE(b.ready());
    for (int i = 0; i < PersonalBaseline::kWarmup - 1; ++i) b.update(true, 60, 40, 3650, 14);
    EXPECT_FALSE(b.ready());
    b.update(true, 60, 40, 3650, 14);
    EXPECT_TRUE(b.ready());
    EXPECT_EQ(b.restingHr(), 60);
    EXPECT_EQ(b.hrv(), 40);
    EXPECT_EQ(b.skinTempC(), 3650);
    EXPECT_EQ(b.respiration(), 14);
}

TEST(Baseline, SentinelBeforeReady) {
    PersonalBaseline b;
    EXPECT_EQ(b.restingHr(), PersonalBaseline::kNotReady);
    EXPECT_EQ(b.hrv(), PersonalBaseline::kNotReady);
    EXPECT_EQ(b.skinTempC(), PersonalBaseline::kNotReady);
    EXPECT_EQ(b.respiration(), PersonalBaseline::kNotReady);
    b.update(true, 60, 40, 3650, 14);  // seeded but not warmed up
    EXPECT_EQ(b.restingHr(), PersonalBaseline::kNotReady);
}

TEST(Baseline, EwmaConvergesToConstant) {
    PersonalBaseline b;
    b.update(true, 80, std::nullopt, std::nullopt, std::nullopt);  // seed away from 60
    for (int i = 0; i < 300; ++i) b.update(true, 60, 40, 3650, 14);
    ASSERT_TRUE(b.ready());
    EXPECT_NEAR(b.restingHr(), 60, 1);
}

TEST(Baseline, EwmaMovesSlowly) {
    PersonalBaseline b;
    for (int i = 0; i < PersonalBaseline::kWarmup; ++i) b.update(true, 60, 40, 3650, 14);
    b.update(true, 100, 40, 3650, 14);
    // 0.05*100 + 0.95*60 = 62
    EXPECT_EQ(b.restingHr(), 62);
}

TEST(Baseline, NonRestingIgnored) {
    PersonalBaseline b;
    for (int i = 0; i < 5; ++i) b.update(true, 60, 40, 3650, 14);
    for (int i = 0; i < 100; ++i) b.update(false, 200, 5, 3900, 40);
    EXPECT_FALSE(b.ready());  // counter did not advance
    for (int i = 0; i < PersonalBaseline::kWarmup - 5; ++i) b.update(true, 60, 40, 3650, 14);
    ASSERT_TRUE(b.ready());
    EXPECT_EQ(b.restingHr(), 60);  // non-resting values never moved the baseline
    EXPECT_EQ(b.hrv(), 40);
}

TEST(Baseline, AbsentChannelsAndPartialUpdates) {
    PersonalBaseline b;
    for (int i = 0; i < PersonalBaseline::kWarmup; ++i)
        b.update(true, 60, std::nullopt, std::nullopt, std::nullopt);
    ASSERT_TRUE(b.ready());  // counter advances regardless of which channels present
    EXPECT_EQ(b.restingHr(), 60);
    EXPECT_EQ(b.hrv(), PersonalBaseline::kNotReady);  // never seeded
    EXPECT_EQ(b.skinTempC(), PersonalBaseline::kNotReady);
    EXPECT_EQ(b.respiration(), PersonalBaseline::kNotReady);
    b.update(true, std::nullopt, 50, std::nullopt, std::nullopt);  // first value seeds directly
    EXPECT_EQ(b.hrv(), 50);
    EXPECT_EQ(b.restingHr(), 60);
}

TEST(Baseline, Reset) {
    PersonalBaseline b;
    for (int i = 0; i < PersonalBaseline::kWarmup; ++i) b.update(true, 60, 40, 3650, 14);
    ASSERT_TRUE(b.ready());
    b.reset();
    EXPECT_FALSE(b.ready());
    EXPECT_EQ(b.restingHr(), PersonalBaseline::kNotReady);
    EXPECT_EQ(b.restingHrSd(), PersonalBaseline::kNotReadySd);
    // reseeds from fresh values, not the old baseline
    for (int i = 0; i < PersonalBaseline::kWarmup; ++i) b.update(true, 90, 20, 3700, 18);
    EXPECT_EQ(b.restingHr(), 90);
    EXPECT_EQ(b.hrv(), 20);
}

// ---- Per-channel EWMA standard deviation (for z-score anomaly detection) --------------------

TEST(Baseline, SdSentinelBeforeReady) {
    PersonalBaseline b;
    EXPECT_EQ(b.restingHrSd(), PersonalBaseline::kNotReadySd);
    b.update(true, 60, 40, 3650, 14);  // seeded, not warmed up
    EXPECT_EQ(b.restingHrSd(), PersonalBaseline::kNotReadySd);
}

TEST(Baseline, ConstantInputHasNearZeroSd) {
    PersonalBaseline b;
    for (int i = 0; i < 60; ++i) b.update(true, 60, 40, 3650, 14);
    ASSERT_TRUE(b.ready());
    EXPECT_NEAR(b.restingHrSd(), 0.0, 0.5);
    EXPECT_NEAR(b.hrvSd(), 0.0, 0.5);
}

TEST(Baseline, VariableInputHasPositiveSd) {
    PersonalBaseline b;
    // Alternate HR +/-5 around 60; EWMA SD settles near sqrt((1-alpha)*25) ~ 4.9 bpm.
    for (int i = 0; i < 120; ++i) b.update(true, (i % 2 == 0) ? 55 : 65, 40, 3650, 14);
    ASSERT_TRUE(b.ready());
    EXPECT_GT(b.restingHrSd(), 2.0);
    EXPECT_LT(b.restingHrSd(), 8.0);
    EXPECT_NEAR(b.hrvSd(), 0.0, 0.5);  // HRV was held constant
}

TEST(Baseline, UnseededChannelSdIsSentinel) {
    PersonalBaseline b;
    for (int i = 0; i < PersonalBaseline::kWarmup; ++i)
        b.update(true, 60, std::nullopt, std::nullopt, std::nullopt);
    ASSERT_TRUE(b.ready());
    EXPECT_EQ(b.hrvSd(), PersonalBaseline::kNotReadySd);  // never seeded
}

// ---- W-4: nightly aggregation and the nightly baseline ----

namespace {
void feedNight(NightlyAggregator& a, uint32_t id, int n, int hr, int hrv, int temp, int resp,
               bool resting = true) {
    for (int i = 0; i < n; ++i) a.add(id, resting, hr, hrv, temp, resp);
}
NightSummary night(uint32_t id, int hr, int hrv = 40, int temp = 3650, int resp = 14) {
    NightSummary s;
    s.nightId = id;
    s.samples = 100;
    s.hr = hr;
    s.hrv = hrv;
    s.skinTempC = temp;
    s.respiration = resp;
    return s;
}
}  // namespace

TEST(NightlyAggregator, OneSummaryPerNightWithChannelMeans) {
    NightlyAggregator a;
    for (int i = 0; i < 20; ++i) {
        // HR alternates 58/62 -> mean 60; other channels constant.
        auto r = a.add(0, true, i % 2 ? 62 : 58, 40, 3650, 14);
        EXPECT_FALSE(r.has_value()) << "no summary while the night is still open";
    }
    auto s = a.add(1, true, 70, 40, 3650, 14);  // night 1 begins -> night 0 closes
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(s->nightId, 0u);
    EXPECT_EQ(s->samples, 20);
    EXPECT_EQ(s->hr, 60);
    EXPECT_EQ(s->hrv, 40);
    EXPECT_EQ(s->skinTempC, 3650);
    EXPECT_EQ(s->respiration, 14);
    // The first step of night 1 was already counted there; a second boundary emits exactly one more.
    for (int i = 0; i < 19; ++i) EXPECT_FALSE(a.add(1, true, 70, 40, 3650, 14).has_value());
    auto s2 = a.add(2, true, 70, 40, 3650, 14);
    ASSERT_TRUE(s2.has_value());
    EXPECT_EQ(s2->nightId, 1u);
    EXPECT_EQ(s2->hr, 70);
}

TEST(NightlyAggregator, NonRestingStepsDoNotContribute) {
    NightlyAggregator a;
    feedNight(a, 0, 15, 60, 40, 3650, 14);
    feedNight(a, 0, 50, 150, 5, 3900, 40, /*resting=*/false);
    auto s = a.add(1, true, 60, 40, 3650, 14);
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(s->samples, 15);
    EXPECT_EQ(s->hr, 60);
}

TEST(NightlyAggregator, SparseNightIsDiscardedAndOldIdIgnored) {
    NightlyAggregator a;
    feedNight(a, 0, NightlyAggregator::kMinNightSamples - 1, 60, 40, 3650, 14);
    EXPECT_FALSE(a.add(1, true, 60, 40, 3650, 14).has_value());  // too few samples: discarded
    feedNight(a, 1, 20, 60, 40, 3650, 14);
    EXPECT_FALSE(a.add(0, true, 99, 40, 3650, 14).has_value());  // older id: ignored, no emit
    auto s = a.add(2, true, 60, 40, 3650, 14);
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(s->nightId, 1u);
    EXPECT_EQ(s->hr, 60);  // the stale id's 99 never entered night 1
}

TEST(NightlyBaseline, ReadyAfterMinNightsAndZeroBeforehand) {
    NightlyBaseline b;
    EXPECT_FALSE(b.ready());
    for (int i = 0; i < NightlyBaseline::kMinNights - 1; ++i) b.update(night(i, 60));
    EXPECT_FALSE(b.ready());
    EXPECT_EQ(b.adverseZ(night(9, 80))[0], 0.0);  // unready: no z
    b.update(night(5, 60));
    EXPECT_TRUE(b.ready());
}

TEST(NightlyBaseline, AdverseZUsesFlooredSdAndDirection) {
    NightlyBaseline b;
    for (int i = 0; i < 7; ++i) b.update(night(i, 60));  // flat: SD 0 -> floors apply
    const auto z = b.adverseZ(night(9, 70, 24, 3710, 20));
    EXPECT_NEAR(z[0], 10.0 / NightlyBaseline::kFloorHr, 1e-9);    // HR +10  -> 3.0
    EXPECT_NEAR(z[1], 16.0 / NightlyBaseline::kFloorHrv, 1e-9);   // HRV -16 -> 3.0 (down is adverse)
    EXPECT_NEAR(z[2], 60.0 / NightlyBaseline::kFloorTemp, 1e-9);  // temp +60 -> 3.0
    EXPECT_NEAR(z[3], 6.0 / NightlyBaseline::kFloorResp, 1e-9);   // resp +6 -> 3.0
    const auto good = b.adverseZ(night(9, 50, 60, 3600, 10));     // all favourable
    for (double v : good) EXPECT_LE(v, 0.0);
    NightSummary absent = night(9, 70);
    absent.hrv = PersonalBaseline::kNotReady;
    EXPECT_EQ(b.adverseZ(absent)[1], 0.0);
}

TEST(NightlyBaseline, UpdateMovesMeanByAlphaAndResetClears) {
    NightlyBaseline b;
    for (int i = 0; i < 6; ++i) b.update(night(i, 60));
    EXPECT_NEAR(b.mean(NightChannel::Hr), 60.0, 1e-9);
    b.update(night(6, 80));
    EXPECT_NEAR(b.mean(NightChannel::Hr), 60.0 + NightlyBaseline::kNightAlpha * 20.0, 1e-9);
    b.reset();
    EXPECT_FALSE(b.ready());
    EXPECT_EQ(b.mean(NightChannel::Hr), -1.0);
}

// ---- Adversarial review (M5): readiness counts the nights a channel was actually present ----

TEST(NightlyBaseline, NightsWithoutAnyChannelDoNotCount) {
    NightlyBaseline b;
    const int absent = PersonalBaseline::kNotReady;
    for (int i = 0; i < NightlyBaseline::kMinNights - 1; ++i) b.update(night(i, absent, absent, absent, absent));
    EXPECT_EQ(b.nights(), 0);
    b.update(night(5, 60, absent, absent, absent));
    EXPECT_EQ(b.nights(), 1);
    EXPECT_EQ(b.nights(NightChannel::Hr), 1);
    EXPECT_FALSE(b.ready());
    EXPECT_FALSE(b.ready(NightChannel::Hr));
    EXPECT_EQ(b.adverseZ(night(6, 75))[0], 0.0);
}

TEST(NightlyBaseline, EachChannelBecomesReadyOnItsOwnNights) {
    NightlyBaseline b;
    const int absent = PersonalBaseline::kNotReady;
    for (int i = 0; i < NightlyBaseline::kMinNights; ++i) b.update(night(i, 60, absent));
    b.update(night(9, 60));  // the first HRV night
    EXPECT_TRUE(b.ready());
    EXPECT_TRUE(b.ready(NightChannel::Hr));
    EXPECT_FALSE(b.ready(NightChannel::Hrv));
    EXPECT_EQ(b.nights(NightChannel::Hrv), 1);
    const auto z = b.adverseZ(night(10, 70, 5));
    EXPECT_GT(z[0], 0.0);
    EXPECT_EQ(z[1], 0.0);  // one HRV night is not an HRV baseline
    for (int i = 0; i < NightlyBaseline::kMinNights - 1; ++i) b.update(night(11 + i, 60));
    EXPECT_TRUE(b.ready(NightChannel::Hrv));
    EXPECT_GT(b.adverseZ(night(20, 60, 5))[1], 0.0);
    b.reset();
    EXPECT_EQ(b.nights(NightChannel::Hr), 0);
    EXPECT_FALSE(b.ready(NightChannel::Hr));
}

// H2: a resynced clock must not leave the aggregator waiting for a night id that never comes.
TEST(NightlyAggregator, RewindReopensAnEarlierNightOnlyWhenTheOpenOneIsLater) {
    NightlyAggregator a;
    feedNight(a, 7, 20, 60, 40, 3650, 14);
    a.rewind(7);  // same night: nothing lost
    a.rewind(8);  // not a rewind
    auto s = a.add(8, true, 60, 40, 3650, 14);
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(s->samples, 20);

    feedNight(a, 4000000000u, 20, 99, 40, 3650, 14);
    a.rewind(9);  // the open night came from an abandoned clock: dropped, not emitted
    feedNight(a, 9, 20, 61, 40, 3650, 14);
    s = a.add(10, true, 60, 40, 3650, 14);
    ASSERT_TRUE(s.has_value());
    EXPECT_EQ(s->nightId, 9u);
    EXPECT_EQ(s->samples, 20);
    EXPECT_EQ(s->hr, 61);
}
