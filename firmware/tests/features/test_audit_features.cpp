#include <gtest/gtest.h>

#include "core/features/audit_features.hpp"

using namespace totem::features;

TEST(WristDetector, TwoOffSkinSamplesClearPresence) {
    WristDetector w;
    EXPECT_TRUE(w.sample(2000));
    EXPECT_TRUE(w.present);
    EXPECT_FALSE(w.sample(100));
    EXPECT_TRUE(w.present);
    EXPECT_TRUE(w.sample(100));
    EXPECT_FALSE(w.present);
}

TEST(HubDay, WakeRepsLapsAndDeadReckoningAddUp) {
    HubDay day;
    day.apply(HubEvent::Step, 120);
    day.apply(HubEvent::Glance);
    day.apply(HubEvent::Rep, 8);
    day.apply(HubEvent::SwimLap, 2);
    day.apply(HubEvent::Pdr, 40);
    EXPECT_EQ(day.steps, 120u);
    EXPECT_TRUE(day.wake);
    EXPECT_EQ(day.reps, 8u);
    EXPECT_EQ(day.swimLaps, 2u);
    EXPECT_EQ(day.pdrCm, 40u);
}

TEST(LoraListen, DutyCycleIsFarBelowContinuousReceive) {
    LoraListen listen;
    EXPECT_TRUE(listen.cadBeforeTx);
    EXPECT_LT(listen.averageMa(), 0.15f);
    EXPECT_GT(listen.averageMa(), 0.05f);
}

TEST(BleSleep, ThirtyTwoKilohertzClockDropsConnectedSleep) {
    BleSleep plain;
    BleSleep clocked;
    clocked.clock32k = true;
    EXPECT_GT(plain.connectedMa(), 3.f);
    EXPECT_NEAR(clocked.connectedMa(), 0.230f, 0.001f);
}

TEST(FuelGauge, PercentAndHoursFromTheCell) {
    FuelGauge g;
    g.fullMah = 300.f;
    g.remainingMah = 150.f;
    g.drawMa = 6.f;
    EXPECT_EQ(g.percent(), 50);
    EXPECT_NEAR(g.hoursLeft(), 25.f, 0.01f);
    g.drawMa = 0.f;
    EXPECT_LT(g.hoursLeft(), 0.f);
}

TEST(AutoBrightness, NightIsDimAndSunIsFull) {
    EXPECT_LT(brightnessFromLux(0.2f), brightnessFromLux(50.f));
    EXPECT_EQ(brightnessFromLux(5000.f), 255);
}

TEST(Haptics, EveryEffectReturnsToStandby) {
    EXPECT_TRUE(playHaptic(HapticId::Sos).standbyAfter);
    EXPECT_EQ(static_cast<int>(playHaptic(HapticId::Message).id), 10);
}

TEST(GnssPower, StillFixIsCyclicAndIdleKeepsBackup) {
    EXPECT_EQ(gnssMode(false, true, false), GnssMode::Backup);
    EXPECT_EQ(gnssMode(true, true, false), GnssMode::Cyclic);
    EXPECT_EQ(gnssMode(true, true, true), GnssMode::Tracking);
    EXPECT_NEAR(gnssMa(GnssMode::Backup), 0.028f, 0.0001f);
    EXPECT_GT(gnssMa(GnssMode::Tracking), gnssMa(GnssMode::Cyclic));
}
