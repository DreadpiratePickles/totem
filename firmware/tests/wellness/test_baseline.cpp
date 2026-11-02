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
    // reseeds from fresh values, not the old baseline
    for (int i = 0; i < PersonalBaseline::kWarmup; ++i) b.update(true, 90, 20, 3700, 18);
    EXPECT_EQ(b.restingHr(), 90);
    EXPECT_EQ(b.hrv(), 20);
}
