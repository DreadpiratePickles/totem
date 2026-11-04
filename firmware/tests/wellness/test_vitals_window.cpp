#include <gtest/gtest.h>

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
