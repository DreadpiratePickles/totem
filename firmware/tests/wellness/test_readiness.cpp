#include <gtest/gtest.h>

#include "core/wellness/baseline.hpp"
#include "core/wellness/readiness.hpp"

using namespace totem::wellness;

namespace {
PersonalBaseline warmBaseline() {
    PersonalBaseline b;
    for (int i = 0; i < PersonalBaseline::kWarmup; ++i) b.update(true, 60, 40, 3650, 14);
    return b;
}
}  // namespace

TEST(Readiness, WarmupSentinel) {
    PersonalBaseline b;
    ReadinessScore r;
    EXPECT_EQ(r.compute(b, 60, 40, 3650), -1);
    b.update(true, 60, 40, 3650, 14);  // seeded but not warmed up
    EXPECT_EQ(r.compute(b, 60, 40, 3650), -1);
}

TEST(Readiness, UnseededChannelIsWarmupSentinel) {
    // Ready, but skin temp never seeded -> getter returns kNotReady -> no score.
    PersonalBaseline b;
    for (int i = 0; i < PersonalBaseline::kWarmup; ++i)
        b.update(true, 60, 40, std::nullopt, 14);
    ASSERT_TRUE(b.ready());
    ReadinessScore r;
    EXPECT_EQ(r.compute(b, 60, 40, 3650), -1);
}

TEST(Readiness, AtBaselineIsNeutral) {
    PersonalBaseline b = warmBaseline();
    ReadinessScore r;
    // round(0.5*50 + 0.3*50 + 0.2*100) = 60
    EXPECT_EQ(ReadinessScore::kNeutral, 60);
    EXPECT_NEAR(r.compute(b, 60, 40, 3650), ReadinessScore::kNeutral, 1);
}

TEST(Readiness, AdverseDeviationLowersScore) {
    PersonalBaseline b = warmBaseline();
    ReadinessScore r;
    int neutral = r.compute(b, 60, 40, 3650);
    int adverse = r.compute(b, 75, 20, 3650);
    EXPECT_LT(adverse, neutral);
    EXPECT_GE(adverse, 0);
    EXPECT_LE(adverse, 100);
}

TEST(Readiness, FavorableDeviationRaisesScore) {
    PersonalBaseline b = warmBaseline();
    ReadinessScore r;
    int neutral = r.compute(b, 60, 40, 3650);
    int favorable = r.compute(b, 55, 60, 3650);
    EXPECT_GT(favorable, neutral);
    EXPECT_LE(favorable, 100);
}

TEST(Readiness, TempDeviationEitherDirectionLowers) {
    PersonalBaseline b = warmBaseline();
    ReadinessScore r;
    int neutral = r.compute(b, 60, 40, 3650);
    EXPECT_LT(r.compute(b, 60, 40, 3700), neutral);  // +0.5 C
    EXPECT_LT(r.compute(b, 60, 40, 3600), neutral);  // -0.5 C
}

// A high-variability baseline makes the same absolute HR rise cost LESS readiness (personal-SD) --
// the SOTA improvement. A flat baseline (SD 0) still reproduces the old raw-unit gains exactly, as
// AtBaselineIsNeutral and the adverse/favourable tests above pin.
TEST(Readiness, HighVariabilityBaselineIsMoreTolerant) {
    PersonalBaseline varied;
    for (int i = 0; i < 120; ++i) varied.update(true, (i % 2 == 0) ? 55 : 65, 40, 3650, 14);
    ASSERT_TRUE(varied.ready());
    ASSERT_GT(varied.restingHrSd(), ReadinessScore::kFloorHr);
    ReadinessScore r;
    const int variedScore = r.compute(varied, varied.restingHr() + 10, 40, 3650);  // +10 bpm
    auto flat = warmBaseline();
    const int flatScore = r.compute(flat, flat.restingHr() + 10, 40, 3650);  // +10 bpm, flat baseline
    EXPECT_GT(variedScore, flatScore);  // variability -> HR rise penalised less -> higher readiness
}

TEST(Readiness, AlwaysClamped) {
    PersonalBaseline b = warmBaseline();
    ReadinessScore r;
    // Best case: HRV and HR saturate at 100, temp at baseline -> 100.
    EXPECT_EQ(r.compute(b, 0, 10000, 3650), 100);
    // Worst case: HRV 0, HR 0, temp saturated at 0 -> 0.
    EXPECT_EQ(r.compute(b, 250, 0, 100000), 0);
    for (int hr : {-1000, 0, 60, 250, 10000})
        for (int hrv : {-1000, 0, 40, 10000})
            for (int t : {0, 3650, 100000}) {
                int s = r.compute(b, hr, hrv, t);
                EXPECT_GE(s, 0);
                EXPECT_LE(s, 100);
            }
}
