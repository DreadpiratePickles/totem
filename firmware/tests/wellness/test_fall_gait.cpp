#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>

#include "core/wellness/fall_gait.hpp"

using namespace totem::wellness;

static SensorSample accel(int32_t mg, uint64_t t) {
    return SensorSample{SensorChannel::AccelMagMilliG, mg, t};
}

// Rest samples at stepMs spacing over [from, to].
static void fillRest(FallGait& g, uint64_t from, uint64_t to, uint64_t stepMs = 100) {
    for (uint64_t t = from; t <= to; t += stepMs) g.onSample(accel(1000, t));
}

TEST(FallGait, DipImpactThenInactivityConfirmsFall) {
    FallGait g;
    g.onSample(accel(300, 0));     // free-fall dip
    g.onSample(accel(3000, 500));  // impact -> CANDIDATE, not yet a fall
    EXPECT_FALSE(g.fallDetected());
    g.onSample(accel(1000, 1000));  // lying still, but not enough time yet
    EXPECT_FALSE(g.fallDetected());
    fillRest(g, 1500, 500 + FallGait::kConfirmMs - 1, 500);  // still lying, observed throughout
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
    fillRest(g, 1500, 500 + FallGait::kConfirmMs, 500);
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
    fillRest(g, FallGait::kImpactWindowMs + 500, FallGait::kImpactWindowMs + FallGait::kConfirmMs - 1, 500);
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
    fillRest(g, 1500, 500 + FallGait::kConfirmMs - 1, 500);
    EXPECT_FALSE(g.fallDetected());
    g.onSample(accel(1010, 500 + FallGait::kConfirmMs));
    EXPECT_TRUE(g.fallDetected());
}

TEST(FallGait, StrongImpactWithoutFreeFallCancelledByMotion) {
    FallGait g;
    g.onSample(accel(FallGait::kStrongImpactMilliG + 100, 500));
    g.onSample(accel(1800, 1000));
    fillRest(g, 1500, 500 + FallGait::kConfirmMs, 500);
    g.onSample(accel(1000, 500 + FallGait::kConfirmMs + 100));
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGait, OrdinaryKnockWithoutFreeFallNeverConfirms) {
    FallGait g;  // above kImpactMilliG but below kStrongImpactMilliG
    g.onSample(accel(1000, 0));
    g.onSample(accel(FallGait::kStrongImpactMilliG - 100, 500));
    fillRest(g, 1000, 500 + FallGait::kConfirmMs - 1, 500);
    g.onSample(accel(1000, 500 + FallGait::kConfirmMs));
    g.onSample(accel(1000, 500 + 2 * FallGait::kConfirmMs));
    EXPECT_FALSE(g.fallDetected());
    EXPECT_GT(FallGait::kStrongImpactMilliG, FallGait::kImpactMilliG);
}

// ---- Adversarial review (H2, H3, M3): timestamps, realistic sample rates, inactivity evidence ----

namespace {

constexpr double kPi = 3.14159265358979323846;

struct FallWave {
    int peakMilliG = 6000;
    bool dip = true;
    double ringMilliG = 0.0;    // amplitude of the decaying settle ring after the impact pulse
    double motionMilliG = 0.0;  // amplitude of 2 Hz motion that continues for the whole tail
    double phaseMs = 0.0;       // sampling phase
};

// The reviewer's waveform: 2 s rest, optional 300 ms free fall, an 80 ms half-sine impact pulse, a
// 400 ms settle (ring with a 120 ms decay), then 12 s of rest or motion.
FallGait runWave(double hz, const FallWave& w) {
    FallGait g;
    const double dt = 1000.0 / hz;
    const double impactStart = 2300.0;
    for (double t = w.phaseMs; t < 15000.0; t += dt) {
        double v = 1000.0;
        if (t >= 2000.0 && t < impactStart) {
            v = w.dip ? 200.0 : 1000.0;
        } else if (t >= impactStart && t < impactStart + 80.0) {
            v = 1000.0 + (w.peakMilliG - 1000.0) * std::sin(kPi * (t - impactStart) / 80.0);
        } else if (t >= impactStart + 80.0) {
            const double u = t - impactStart - 80.0;
            if (u < 400.0) v = 1000.0 + w.ringMilliG * std::cos(u / 400.0 * 10.0 * kPi) * std::exp(-u / 120.0);
            v += w.motionMilliG * std::sin(2.0 * kPi * 2.0 * u / 1000.0);
        }
        g.onSample(accel(static_cast<int32_t>(std::lround(v)), static_cast<uint64_t>(std::llround(t))));
    }
    return g;
}

constexpr double kRates[] = {25.0, 50.0, 100.0, 200.0};
constexpr double kPhases[] = {0.0, 0.25, 0.5, 0.75};  // fraction of a sample period

void walk(FallGait& g, uint64_t from, int nSteps) {
    for (int k = 0; k < nSteps; ++k) {
        g.onSample(accel(1000, from + static_cast<uint64_t>(k) * 500));
        g.onSample(accel(2000, from + static_cast<uint64_t>(k) * 500 + 250));
    }
}

// Free fall, impact, then dense stillness well past the confirmation window.
void feedFall(FallGait& g, uint64_t t0) {
    g.onSample(accel(100, t0));
    g.onSample(accel(5000, t0 + 300));
    fillRest(g, t0 + 400, t0 + 300 + FallGait::kConfirmMs + 500);
}

constexpr uint64_t kFarFuture = UINT64_MAX;

}  // namespace

// H3: the impact pulse's own tail and a decaying settle ring must not cancel a real fall.
TEST(FallGaitRates, RealFallConfirmsAtEveryRateWithAndWithoutRinging) {
    for (double hz : kRates)
        for (double ring : {0.0, 800.0})
            for (bool dip : {true, false})
                for (double ph : kPhases) {
                    FallWave w;
                    w.dip = dip;
                    w.ringMilliG = ring;
                    w.phaseMs = ph * 1000.0 / hz;
                    EXPECT_TRUE(runWave(hz, w).fallDetected())
                        << "hz=" << hz << " ring=" << ring << " dip=" << dip << " phase=" << ph;
                }
}

TEST(FallGaitRates, ContinuedActivityAfterImpactIsRejectedAtEveryRate) {
    for (double hz : kRates)
        for (bool dip : {true, false})
            for (double ph : kPhases) {
                FallWave w;
                w.dip = dip;
                w.ringMilliG = 800.0;
                w.motionMilliG = 600.0;
                w.phaseMs = ph * 1000.0 / hz;
                EXPECT_FALSE(runWave(hz, w).fallDetected()) << "hz=" << hz << " dip=" << dip << " phase=" << ph;
            }
}

TEST(FallGaitRates, OrdinaryKnockWithoutDipIsRejectedAtEveryRate) {
    for (double hz : kRates)
        for (double ring : {0.0, 800.0})
            for (double ph : kPhases) {
                FallWave w;
                w.peakMilliG = FallGait::kStrongImpactMilliG - 100;
                w.dip = false;
                w.ringMilliG = ring;
                w.phaseMs = ph * 1000.0 / hz;
                EXPECT_FALSE(runWave(hz, w).fallDetected()) << "hz=" << hz << " ring=" << ring;
            }
}

TEST(FallGaitRates, ReportedImpactIsThePulsePeakNotItsLastStrongSample) {
    const FallGait strong = runWave(100.0, FallWave{});
    ASSERT_TRUE(strong.fallDetected());
    EXPECT_EQ(strong.lastImpactMilliG(), 6000);
    FallWave mild;  // below kStrongImpactMilliG: only the dip opens the candidate
    mild.peakMilliG = 3500;
    const FallGait g = runWave(100.0, mild);
    ASSERT_TRUE(g.fallDetected());
    EXPECT_EQ(g.lastImpactMilliG(), 3500);
}

TEST(FallGait, MotionInsideSettleIsForgivenAndAtItsEndCancels) {
    for (bool atEnd : {false, true}) {
        FallGait g;
        g.onSample(accel(300, 0));
        g.onSample(accel(3000, 500));
        g.onSample(accel(1800, 500 + FallGait::kSettleMs - (atEnd ? 0 : 1)));
        fillRest(g, 500 + FallGait::kSettleMs + 50, 500 + FallGait::kConfirmMs + 1000, 50);
        EXPECT_EQ(g.fallDetected(), !atEnd);
    }
}

TEST(FallGait, MotionLateInTheConfirmationWindowCancels) {
    FallGait g;
    g.onSample(accel(300, 0));
    g.onSample(accel(3000, 500));
    fillRest(g, 600, 500 + FallGait::kConfirmMs - 100);
    g.onSample(accel(1800, 500 + FallGait::kConfirmMs - 50));
    fillRest(g, 500 + FallGait::kConfirmMs, 500 + 3 * FallGait::kConfirmMs);
    EXPECT_FALSE(g.fallDetected());
}

// Dense stillness after the dip window closed is still not a fall.
TEST(FallGait, ExpiredDipThenImpactThenDenseStillnessIsNotFall) {
    FallGait g;
    g.onSample(accel(300, 0));
    g.onSample(accel(3000, FallGait::kImpactWindowMs + 1));
    fillRest(g, FallGait::kImpactWindowMs + 100, FallGait::kImpactWindowMs + 3 * FallGait::kConfirmMs);
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGait, StrongImpactAfterAnExpiredDipIsStillACandidate) {
    FallGait g;
    g.onSample(accel(300, 0));
    const uint64_t impact = FallGait::kImpactWindowMs + 1;
    g.onSample(accel(5000, impact));  // too late for the dip, but strong enough on its own
    fillRest(g, impact + 100, impact + FallGait::kConfirmMs + 100);
    EXPECT_TRUE(g.fallDetected());
}

// M3: inactivity has to be evidenced.
TEST(FallGait, KnockThenEightHoursOfNothingThenOneRestSampleIsNotFall) {
    FallGait g;
    g.onSample(accel(1000, 0));
    g.onSample(accel(4500, 1000));
    g.onSample(accel(1000, 1000 + 8ull * 3600 * 1000));
    EXPECT_FALSE(g.fallDetected());
    fillRest(g, 1100 + 8ull * 3600 * 1000, 20000 + 8ull * 3600 * 1000);
    EXPECT_FALSE(g.fallDetected());  // the stale candidate is gone, not merely delayed
}

TEST(FallGait, FirstEverStrongSampleAndOneRestSampleIsNotFall) {
    FallGait g;
    g.onSample(accel(4100, 0));
    g.onSample(accel(1000, FallGait::kConfirmMs));
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGait, LargeGapInsideTheConfirmationWindowCancels) {
    FallGait g;
    g.onSample(accel(1000, 0));
    g.onSample(accel(4500, 1000));
    fillRest(g, 1100, 3000);
    fillRest(g, 3000 + FallGait::kMaxInactivityGapMs + 1, 20000);
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGait, GapAtTheLimitStillConfirms) {
    FallGait g;
    g.onSample(accel(1000, 0));
    g.onSample(accel(4500, 1000));
    fillRest(g, 1100, 3000);
    fillRest(g, 3000 + FallGait::kMaxInactivityGapMs, 20000);
    EXPECT_TRUE(g.fallDetected());
}

TEST(FallGait, GapBeforeTheFirstRestSampleCancels) {
    FallGait g;
    g.onSample(accel(1000, 0));
    g.onSample(accel(4500, 1000));
    fillRest(g, 1000 + FallGait::kMaxInactivityGapMs + 1, 20000);
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGait, TooFewRestSamplesDoNotConfirmAndDuplicatesAreNotEvidence) {
    static_assert(FallGait::kMinInactivitySamples == 5);
    FallGait g;
    g.onSample(accel(4500, 1000));
    for (uint64_t t : {2500u, 4000u, 5500u, 6900u})  // 4 distinct times, each within the gap limit
        for (int dup = 0; dup < 20; ++dup) g.onSample(accel(1000, t));
    EXPECT_FALSE(g.fallDetected());
    g.onSample(accel(1000, 8000));  // the fifth
    EXPECT_TRUE(g.fallDetected());
}

TEST(FallGait, OneHertzStillnessIsEnoughEvidence) {
    FallGait g;
    g.onSample(accel(1000, 0));
    g.onSample(accel(4500, 1000));
    fillRest(g, 2000, 5000, 1000);
    EXPECT_FALSE(g.fallDetected());
    g.onSample(accel(1000, 6000));
    EXPECT_TRUE(g.fallDetected());
}

TEST(FallGait, RestSamplesInsideSettleAreNotEvidence) {
    FallGait g;
    g.onSample(accel(4500, 1000));
    fillRest(g, 1010, 1000 + FallGait::kSettleMs - 1, 10);  // dense, but all inside the settle
    for (uint64_t t : {2900u, 4300u, 5700u, 7000u}) g.onSample(accel(1000, t));
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGait, MotionWithADuplicateTimestampCancels) {
    FallGait g;
    g.onSample(accel(4500, 1000));
    fillRest(g, 1100, 3000);
    g.onSample(accel(2000, 3000));  // same timestamp as the last rest sample
    fillRest(g, 3100, 20000);
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGait, MotionAtTheImpactTimestampThenOneRestSampleIsNotFall) {
    FallGait g;
    g.onSample(accel(4500, 1000));
    g.onSample(accel(2000, 1000));
    g.onSample(accel(1000, 6000));
    EXPECT_FALSE(g.fallDetected());
}

// A frozen clock cannot hide an unlimited amount of motion inside the settle interval.
TEST(FallGait, SettleIsBoundedInSamplesUnderAFrozenClock) {
    for (int extra : {0, 1}) {
        FallGait g;
        g.onSample(accel(4500, 1000));
        for (int i = 0; i < FallGait::kMaxSettleSamples + extra; ++i) g.onSample(accel(2000, 1000));
        fillRest(g, 1100, 20000);
        EXPECT_EQ(g.fallDetected(), extra == 0);
    }
}

// A second impact (the body bounces) gets a settle and an evidence count of its own.
TEST(FallGait, SecondImpactRestartsTheSettleAndItsSampleBound) {
    FallGait g;
    g.onSample(accel(4500, 1000));
    for (uint64_t i = 1; i <= 150; ++i) g.onSample(accel(i % 2 ? 1600 : 1000, 1000 + 3 * i));  // 450 ms
    g.onSample(accel(4600, 1460));
    for (uint64_t i = 1; i <= 150; ++i) g.onSample(accel(i % 2 ? 1600 : 1000, 1460 + 3 * i));
    fillRest(g, 2000, 1460 + FallGait::kConfirmMs - 1);
    EXPECT_FALSE(g.fallDetected());  // timed from the second impact
    fillRest(g, 1460 + FallGait::kConfirmMs, 1460 + FallGait::kConfirmMs + 100);
    EXPECT_TRUE(g.fallDetected());
}

TEST(FallGait, StillnessBeforeASecondImpactIsNotEvidenceAfterIt) {
    FallGait g;
    g.onSample(accel(4500, 1000));
    fillRest(g, 1100, 4000);
    g.onSample(accel(4500, 4100));
    for (uint64_t t : {5500u, 6900u, 8300u, 9700u}) g.onSample(accel(1000, t));
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGait, FirstEverSampleAboveThresholdIsNotAStep) {
    FallGait g;
    g.onSample(accel(1600, 0));
    EXPECT_EQ(g.steps(), 0u);
    EXPECT_EQ(g.cadence(), 0);
    g.onSample(accel(1000, 400));
    g.onSample(accel(1600, 800));  // a real crossing
    EXPECT_EQ(g.steps(), 1u);
}

// H2: timestamps.
TEST(FallGaitTime, OneFutureTimestampDoesNotDisableFallOrSteps) {
    FallGait g;
    g.onSample(accel(1000, 0));
    g.onSample(accel(1000, kFarFuture));
    feedFall(g, 1000);
    EXPECT_TRUE(g.fallDetected());
    walk(g, 30000, 40);
    EXPECT_EQ(g.steps(), 1u + 40u);  // the impact's own crossing, then 40 steps
    EXPECT_EQ(g.cadence(), 120);
}

TEST(FallGaitTime, FirstEverTimestampInTheFarFutureRecoversWithoutLosingTheFall) {
    FallGait g;
    g.onSample(accel(1000, kFarFuture));
    feedFall(g, 1000);  // the dip and the impact are the first two samples after the bad one
    EXPECT_TRUE(g.fallDetected());
    walk(g, 30000, 40);
    EXPECT_EQ(g.cadence(), 120);
}

TEST(FallGaitTime, PlausibleFutureGlitchRecoversWithinTheResyncRun) {
    FallGait g;
    walk(g, 0, 4);
    g.onSample(accel(1000, 60000));  // within kMaxForwardStepMs of the stream: believed at first
    EXPECT_EQ(g.cadence(), 0);
    walk(g, 2000, 20);
    EXPECT_EQ(g.steps(), 24u);  // none lost: the held-back run is replayed
    EXPECT_EQ(g.cadence(), 120);
    feedFall(g, 20000);
    EXPECT_TRUE(g.fallDetected());
}

TEST(FallGaitTime, RepeatedFarFutureDuplicatesDoNotHoldTheWedge) {
    FallGait g;
    g.onSample(accel(1000, kFarFuture));
    for (int k = 0; k < 20; ++k) {
        g.onSample(accel(1000, 1000 + static_cast<uint64_t>(k) * 500));
        g.onSample(accel(1000, kFarFuture));
        g.onSample(accel(2000, 1250 + static_cast<uint64_t>(k) * 500));
    }
    EXPECT_EQ(g.steps(), 20u);
}

TEST(FallGaitTime, OneFutureTimestampDuringConfirmationDoesNotDropTheFall) {
    FallGait g;
    g.onSample(accel(100, 1000));
    g.onSample(accel(5000, 1300));
    fillRest(g, 1400, 3000);
    g.onSample(accel(1000, kFarFuture));
    fillRest(g, 3100, 7000);
    EXPECT_TRUE(g.fallDetected());
}

TEST(FallGaitTime, LateSamplesShorterThanTheResyncRunAreIgnored) {
    FallGait g;
    walk(g, 100000, 20);
    const int cadence = g.cadence();
    const uint32_t steps = g.steps();
    for (int i = 0; i < static_cast<int>(FallGait::kResyncSamples) - 1; ++i)
        g.onSample(accel(i % 2 ? 2000 : 1000, 5000 + static_cast<uint64_t>(i) * 300));
    EXPECT_EQ(g.steps(), steps);
    EXPECT_EQ(g.cadence(), cadence);
    walk(g, 110000, 20);  // the stream goes on as if nothing happened
    EXPECT_EQ(g.steps(), steps + 20u);
    EXPECT_EQ(g.cadence(), 120);
}

TEST(FallGaitTime, InterleavedLateSamplesNeverMoveALiveClock) {
    FallGait g;
    g.onSample(accel(1000, 100000));
    for (int i = 1; i <= 100; ++i) {
        g.onSample(accel(1000, 100000 + static_cast<uint64_t>(i) * 100));  // the live stream advances
        g.onSample(accel(i % 2 ? 2000 : 1000, 1000 + static_cast<uint64_t>(i) * 300));  // late, ordered
    }
    EXPECT_EQ(g.steps(), 0u);
}

TEST(FallGaitTime, DisorderedLateSamplesNeverMoveTheClock) {
    FallGait g;
    g.onSample(accel(1000, 100000));
    for (int i = 0; i < 100; ++i) g.onSample(accel(i % 2 ? 2000 : 1000, 90000 - static_cast<uint64_t>(i) * 500));
    EXPECT_EQ(g.steps(), 0u);
    g.onSample(accel(2000, 100500));  // still on the original clock
    EXPECT_EQ(g.steps(), 1u);
}

TEST(FallGaitTime, ResyncAcrossTheWholeClockRangeNeverUnderflows) {
    FallGait g;
    walk(g, kFarFuture - 10000, 18);  // ends 1.25 s before the top of the range
    EXPECT_GT(g.cadence(), 0);
    const uint32_t before = g.steps();
    for (int i = 0; i < static_cast<int>(FallGait::kResyncSamples); ++i)
        g.onSample(accel(1000, static_cast<uint64_t>(i) * 100));
    EXPECT_EQ(g.cadence(), 0);  // steps of the abandoned clock do not count in the new window
    EXPECT_EQ(g.steps(), before);
    walk(g, 2000, 20);
    EXPECT_EQ(g.cadence(), 120);
    EXPECT_EQ(g.steps(), before + 20u);
}

TEST(FallGaitTime, ResyncDropsACandidateOpenedOnTheAbandonedClock) {
    FallGait g;
    g.onSample(accel(1000, 999000));
    g.onSample(accel(4500, 1000000));
    for (int i = 0; i < 200; ++i) g.onSample(accel(1000, 1000 + static_cast<uint64_t>(i) * 100));
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGaitTime, ResyncDropsADipSeenOnTheAbandonedClock) {
    FallGait g;
    g.onSample(accel(1000, 999000));
    g.onSample(accel(100, 1000000));
    for (int i = 0; i < 20; ++i) g.onSample(accel(1000, 1000 + static_cast<uint64_t>(i) * 100));
    g.onSample(accel(3000, 3000));  // an ordinary knock: no dip on this clock
    fillRest(g, 3100, 20000);
    EXPECT_FALSE(g.fallDetected());
}

TEST(FallGaitTime, StepsOfTheAbandonedClockNeverReappearInTheCadence) {
    FallGait g;
    walk(g, 100000, 4);
    fillRest(g, 90000, 102000);  // resyncs back, then stands still through the abandoned step times
    EXPECT_EQ(g.cadence(), 0);
    EXPECT_EQ(g.steps(), 4u);
}

// A real pause (watch off the wrist) longer than kMaxForwardStepMs: the new time is adopted.
TEST(FallGaitTime, LongRealPauseIsAdoptedAndNothingIsLost) {
    FallGait g;
    walk(g, 0, 4);
    walk(g, 8ull * 3600 * 1000, 20);
    EXPECT_EQ(g.steps(), 24u);
    EXPECT_EQ(g.cadence(), 120);
}
