#include <gtest/gtest.h>

#include <vector>

#include "core/wellness/vitals_window.hpp"

using namespace totem::wellness;

namespace {
SensorSample s(SensorChannel c, int32_t v, uint64_t t) { return SensorSample{c, v, t}; }
}  // namespace

// Hand computation: RR = {800,810,790,805,815}.
// Successive diffs +10,-20,+15,+10 -> squares 100,400,225,100 (sum 825) -> mean 206.25
// -> sqrt = 14.36 -> round 14.
// SDNN: mean 804; deviations -4,6,-14,1,11 -> squares 16,36,196,1,121 (sum 370)
// -> population mean 74 -> sqrt = 8.60 -> round 9.
TEST(VitalsWindow, RmssdSdnnMatchHandComputed) {
    VitalsWindow w;
    const int rr[] = {800, 810, 790, 805, 815};
    for (int i = 0; i < 5; ++i) w.onSample(s(SensorChannel::RrInterval, rr[i], i * 1000u));
    ASSERT_TRUE(w.rmssd().has_value());
    ASSERT_TRUE(w.sdnn().has_value());
    EXPECT_EQ(*w.rmssd(), 14);
    EXPECT_EQ(*w.sdnn(), 9);
}

TEST(VitalsWindow, EmptyAndBelowMinAreNullopt) {
    VitalsWindow w;
    EXPECT_FALSE(w.hr().has_value());
    EXPECT_FALSE(w.spo2().has_value());
    EXPECT_FALSE(w.respiration().has_value());
    EXPECT_FALSE(w.rmssd().has_value());
    EXPECT_FALSE(w.sdnn().has_value());

    w.onSample(s(SensorChannel::RrInterval, 800, 0));
    EXPECT_FALSE(w.rmssd().has_value());  // one element: no div-by-zero
    EXPECT_FALSE(w.sdnn().has_value());
    w.onSample(s(SensorChannel::RrInterval, 810, 1000));
    EXPECT_FALSE(w.rmssd().has_value());
    EXPECT_FALSE(w.sdnn().has_value());
}

TEST(VitalsWindow, MinRrGateOpensAtFive) {
    VitalsWindow w;
    for (int i = 0; i < 4; ++i) w.onSample(s(SensorChannel::RrInterval, 800 + i, i * 1000u));
    EXPECT_FALSE(w.rmssd().has_value());
    EXPECT_FALSE(w.sdnn().has_value());
    w.onSample(s(SensorChannel::RrInterval, 804, 4000));
    EXPECT_TRUE(w.rmssd().has_value());
    EXPECT_TRUE(w.sdnn().has_value());
}

TEST(VitalsWindow, HrMeanOverWindow) {
    VitalsWindow w;
    w.onSample(s(SensorChannel::HeartRate, 70, 0));
    w.onSample(s(SensorChannel::HeartRate, 72, 1000));
    w.onSample(s(SensorChannel::HeartRate, 74, 2000));
    ASSERT_TRUE(w.hr().has_value());
    EXPECT_EQ(*w.hr(), 72);
}

TEST(VitalsWindow, Spo2AndRespirationMeansRounded) {
    VitalsWindow w;
    w.onSample(s(SensorChannel::Spo2, 97, 0));
    w.onSample(s(SensorChannel::Spo2, 98, 1000));  // mean 97.5 -> 98
    w.onSample(s(SensorChannel::Respiration, 14, 0));
    w.onSample(s(SensorChannel::Respiration, 16, 1000));  // mean 15
    EXPECT_EQ(*w.spo2(), 98);
    EXPECT_EQ(*w.respiration(), 15);
}

TEST(VitalsWindow, HrRollsOffAfter60s) {
    VitalsWindow w;
    w.onSample(s(SensorChannel::HeartRate, 100, 0));
    w.onSample(s(SensorChannel::HeartRate, 60, 70000));  // 100 is 70 s old -> dropped
    ASSERT_TRUE(w.hr().has_value());
    EXPECT_EQ(*w.hr(), 60);
}

TEST(VitalsWindow, HrSampleExactlyAtSpanBoundaryIsKept) {
    VitalsWindow w;
    w.onSample(s(SensorChannel::HeartRate, 100, 0));
    w.onSample(s(SensorChannel::HeartRate, 60, 60000));  // age == 60000 -> kept
    EXPECT_EQ(*w.hr(), 80);
}

TEST(VitalsWindow, RrRollsOffAfter5Minutes) {
    VitalsWindow w;
    const int rr[] = {800, 810, 790, 805, 815};
    for (int i = 0; i < 5; ++i) w.onSample(s(SensorChannel::RrInterval, rr[i], i * 1000u));
    ASSERT_TRUE(w.rmssd().has_value());
    // A sample 10 minutes later evicts all five; only 1 remains -> below gate.
    w.onSample(s(SensorChannel::RrInterval, 800, 600000));
    EXPECT_FALSE(w.rmssd().has_value());
    EXPECT_FALSE(w.sdnn().has_value());
}

TEST(VitalsWindow, NewestSampleOnAnyChannelAdvancesAllWindows) {
    VitalsWindow w;
    w.onSample(s(SensorChannel::HeartRate, 100, 0));
    // An RR sample 2 minutes later: HR (60 s span) is stale relative to newest t.
    w.onSample(s(SensorChannel::RrInterval, 800, 120000));
    EXPECT_FALSE(w.hr().has_value());
}

TEST(VitalsWindow, IgnoresUnrelatedChannelsAndOutOfOrderSamples) {
    VitalsWindow w;
    w.onSample(s(SensorChannel::SkinTempC, 3400, 0));
    w.onSample(s(SensorChannel::AccelMagMilliG, 1000, 0));
    EXPECT_FALSE(w.hr().has_value());
    // Older-than-newest sample must not underflow the cutoff computation.
    w.onSample(s(SensorChannel::HeartRate, 70, 5000));
    w.onSample(s(SensorChannel::HeartRate, 74, 1000));
    EXPECT_EQ(*w.hr(), 72);
}

TEST(VitalsWindow, IdenticalRrGivesZeroHrv) {
    VitalsWindow w;
    for (int i = 0; i < 5; ++i) w.onSample(s(SensorChannel::RrInterval, 800, i * 1000u));
    EXPECT_EQ(*w.rmssd(), 0);
    EXPECT_EQ(*w.sdnn(), 0);
}

// A dropout (lost contact / motion) leaves two RR samples far apart in time that are NOT
// consecutive beats. Differencing across that gap used to corrupt RMSSD; it must be skipped.
// Here every genuine consecutive pair has diff 0 (steady 800 ms, then steady 500 ms after a
// 90 s dropout), so a correct RMSSD is 0. The old code differenced 800 -> 500 across the gap
// and reported ~113.
TEST(VitalsWindow, RmssdSkipsDifferenceAcrossDropoutGap) {
    VitalsWindow w;
    // Clean resting run: 800 ms intervals, arriving ~1 s apart (opens the >=5 gate).
    for (int i = 0; i < 5; ++i) w.onSample(s(SensorChannel::RrInterval, 800, i * 1000u));
    // 90 s gap with no RR, then a clean higher-HR run: 500 ms intervals ~600 ms apart.
    w.onSample(s(SensorChannel::RrInterval, 500, 94000));  // gap pair: skipped
    w.onSample(s(SensorChannel::RrInterval, 500, 94600));
    w.onSample(s(SensorChannel::RrInterval, 500, 95200));
    ASSERT_TRUE(w.rmssd().has_value());
    EXPECT_EQ(*w.rmssd(), 0);
}

// ---- W-3: Lipponen & Tarvainen 2019 beat classification ahead of RMSSD / SDNN ----
namespace {
// 32 beats, ~800 ms with small variability, arriving at their own cumulative times.
std::vector<int> cleanRr() {
    const int pat[8] = {800, 812, 795, 805, 790, 810, 802, 798};
    std::vector<int> v;
    for (int i = 0; i < 32; ++i) v.push_back(pat[i % 8]);
    return v;
}
void feed(VitalsWindow& w, const std::vector<int>& rr) {
    uint64_t t = 0;
    for (int v : rr) {
        t += static_cast<uint64_t>(v);
        w.onSample(s(SensorChannel::RrInterval, v, t));
    }
}
}  // namespace

// Hand computation (Python): clean series RMSSD 12.65 -> 13, SDNN 6.93 -> 7.
TEST(VitalsWindow, CleanBeatsAreNotAltered) {
    VitalsWindow w;
    feed(w, cleanRr());
    EXPECT_EQ(w.rrArtifacts().total(), 0);
    EXPECT_EQ(*w.rmssd(), 13);
    EXPECT_EQ(*w.sdnn(), 7);
}

// A missed beat (790 + 810 merged into 1600) used to inflate HRV: raw RMSSD 206, SDNN 141.
// Corrected (1600 -> 800 + 800): RMSSD 11.78 -> 12, SDNN 6.46 -> 6.
TEST(VitalsWindow, MissedBeatDoesNotInflateHrv) {
    auto rr = cleanRr();
    rr[12] = 1600;
    rr.erase(rr.begin() + 13);
    VitalsWindow w;
    feed(w, rr);
    EXPECT_EQ(w.rrArtifacts().missed, 1);
    EXPECT_EQ(*w.rmssd(), 12);
    EXPECT_EQ(*w.sdnn(), 6);
}

// An ectopic pair 560 / 1040 is replaced by their mean (800, 800): same corrected result as above.
TEST(VitalsWindow, EctopicBeatDoesNotInflateHrv) {
    auto rr = cleanRr();
    rr[12] = 560;
    rr[13] = 1040;
    VitalsWindow w;
    feed(w, rr);
    EXPECT_EQ(w.rrArtifacts().ectopic, 1);
    EXPECT_EQ(*w.rmssd(), 12);
    EXPECT_EQ(*w.sdnn(), 6);
}

TEST(VitalsWindow, ExtraBeatDoesNotInflateHrv) {
    auto rr = cleanRr();
    rr[12] = 395;  // one 790 ms beat detected twice
    rr.insert(rr.begin() + 13, 395);
    VitalsWindow w;
    feed(w, rr);
    EXPECT_EQ(w.rrArtifacts().extra, 1);
    EXPECT_EQ(*w.rmssd(), 13);  // merged back to the clean series
    EXPECT_EQ(*w.sdnn(), 7);
}

TEST(VitalsWindow, CorrectionIsDeterministic) {
    auto rr = cleanRr();
    rr[12] = 560;
    rr[13] = 1040;
    VitalsWindow a, b;
    feed(a, rr);
    feed(b, rr);
    EXPECT_EQ(*a.rmssd(), *b.rmssd());
    EXPECT_EQ(*a.sdnn(), *b.sdnn());
}

// The RrGap dropout handling still applies: a 90 s gap splits the window into two runs, each of
// which is classified on its own, and no difference is taken across the gap.
TEST(VitalsWindow, RrGapStillSplitsRunsBeforeClassification) {
    VitalsWindow w;
    const auto run = cleanRr();
    uint64_t t = 0;
    for (int v : run) {
        t += static_cast<uint64_t>(v);
        w.onSample(s(SensorChannel::RrInterval, v, t));
    }
    t += 90000;  // dropout
    for (int v : run) {
        t += static_cast<uint64_t>(v / 2);
        w.onSample(s(SensorChannel::RrInterval, v / 2, t));  // a faster run, 400 ms intervals
    }
    EXPECT_EQ(w.rrArtifacts().total(), 0);
    // Differencing across the gap (800 -> 400) would give ~50 ms; within-run diffs are ~13/7.
    EXPECT_LT(*w.rmssd(), 15);
}

// ---- Adversarial review (L5, H2): a frozen clock cannot grow the window; a bad timestamp cannot wedge it ----

TEST(VitalsWindow, FrozenTimestampIsCappedByCountKeepingTheNewest) {
    const std::size_t n = VitalsWindow::kMaxPoints;
    for (SensorChannel c : {SensorChannel::HeartRate, SensorChannel::Spo2, SensorChannel::Respiration}) {
        VitalsWindow w;
        auto read = [&] { return c == SensorChannel::HeartRate ? w.hr() : c == SensorChannel::Spo2 ? w.spo2() : w.respiration(); };
        for (std::size_t i = 0; i < n; ++i) w.onSample(s(c, 100, 5));
        EXPECT_EQ(*read(), 100);
        for (std::size_t i = 0; i < n; ++i) w.onSample(s(c, 60, 5));
        EXPECT_EQ(*read(), 60) << "the oldest points must have been dropped";
    }
}

TEST(VitalsWindow, FrozenTimestampIsCappedForRrToo) {
    VitalsWindow w;
    for (std::size_t i = 0; i < VitalsWindow::kMaxPoints; ++i)
        w.onSample(s(SensorChannel::RrInterval, i % 2 ? 900 : 700, 5));
    EXPECT_GT(*w.sdnn(), 0);
    for (std::size_t i = 0; i < VitalsWindow::kMaxPoints; ++i) w.onSample(s(SensorChannel::RrInterval, 800, 5));
    EXPECT_EQ(*w.rmssd(), 0);
    EXPECT_EQ(*w.sdnn(), 0);
}

TEST(VitalsWindow, CapHoldsAFullFiveMinutesOfFastBeats) {
    // 300 bpm for the whole RR span: the cap must not trim genuine data.
    EXPECT_GE(VitalsWindow::kMaxPoints, VitalsWindow::kRrSpanMs / 200);
}

TEST(VitalsWindow, OneFutureTimestampDoesNotDisableTheWindow) {
    for (uint64_t bad : {UINT64_MAX, uint64_t{24} * 3600 * 1000}) {
        VitalsWindow w;
        w.onSample(s(SensorChannel::HeartRate, 70, 1000));
        w.onSample(s(SensorChannel::HeartRate, 200, bad));
        const int n = static_cast<int>(VitalsWindow::kResyncSamples);
        for (int i = 0; i < n + 2; ++i) w.onSample(s(SensorChannel::HeartRate, 72, 2000 + static_cast<uint64_t>(i) * 1000));
        ASSERT_TRUE(w.hr().has_value());
        EXPECT_EQ(*w.hr(), 72);  // and the future reading was purged with its clock
    }
}

TEST(VitalsWindow, ResyncTakesTheNewestTimeOfTheRunNotItsLast) {
    VitalsWindow w;
    w.onSample(s(SensorChannel::Spo2, 98, 1000000000));
    for (int i = 0; i < static_cast<int>(VitalsWindow::kResyncSamples); ++i)
        w.onSample(s(SensorChannel::HeartRate, 72, i == 3 ? 100000 : 1000 + static_cast<uint64_t>(i) * 1000));
    EXPECT_FALSE(w.hr().has_value());  // the last sample (8000) is over 60 s behind 100000
    w.onSample(s(SensorChannel::HeartRate, 75, 50000));  // 50 s behind: kept
    ASSERT_TRUE(w.hr().has_value());
    EXPECT_EQ(*w.hr(), 75);
}

TEST(VitalsWindow, FewerStaleSamplesThanTheResyncRunAreIgnored) {
    VitalsWindow w;
    const uint64_t now = 10000000;
    w.onSample(s(SensorChannel::HeartRate, 80, now));
    for (int round = 0; round < 5; ++round) {
        for (int i = 0; i < static_cast<int>(VitalsWindow::kResyncSamples) - 1; ++i)
            w.onSample(s(SensorChannel::HeartRate, 50, 1000 + static_cast<uint64_t>(i) * 1000));
        ASSERT_TRUE(w.hr().has_value());
        EXPECT_EQ(*w.hr(), 80);
        w.onSample(s(SensorChannel::HeartRate, 80, now + static_cast<uint64_t>(round) * 100));  // a live sample ends the run
    }
}

TEST(VitalsWindow, StaleSamplesThatDisagreeWithEachOtherNeverResync) {
    VitalsWindow w;
    const uint64_t now = 1000000000;
    w.onSample(s(SensorChannel::HeartRate, 80, now));
    for (int i = 0; i < 200; ++i)
        w.onSample(s(SensorChannel::HeartRate, 50, i % 2 ? 1000 : 500000000));
    ASSERT_TRUE(w.hr().has_value());
    EXPECT_EQ(*w.hr(), 80);
}

// A backlog that is merely late (inside the RR span) is ordinary out-of-order data, however long.
TEST(VitalsWindow, LateBacklogInsideTheRrSpanNeverMovesTheClock) {
    VitalsWindow w;
    const uint64_t now = 1000000;
    w.onSample(s(SensorChannel::HeartRate, 80, now));
    for (int i = 0; i < 100; ++i)
        w.onSample(s(SensorChannel::RrInterval, 800, now - VitalsWindow::kRrSpanMs + static_cast<uint64_t>(i) * 800));
    ASSERT_TRUE(w.hr().has_value());
    EXPECT_EQ(*w.hr(), 80);
    EXPECT_EQ(*w.rmssd(), 0);
}
