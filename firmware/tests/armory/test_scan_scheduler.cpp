#include <gtest/gtest.h>

#include "core/armory/observation.hpp"
#include "core/armory/scan_scheduler.hpp"

using namespace totem::armory;

namespace {
constexpr uint8_t kBle = static_cast<uint8_t>(Band::Ble);
constexpr uint8_t kWifi = static_cast<uint8_t>(Band::Wifi24);
}  // namespace

TEST(ScanScheduler, OneBandPinned) {
    ScanScheduler s;
    s.setNeededBands(kBle);
    EXPECT_EQ(s.step(0), Band::Ble);
    EXPECT_EQ(s.step(100), Band::Ble);
    EXPECT_EQ(s.step(1000), Band::Ble);
    EXPECT_EQ(s.activeMask(), kBle);

    s.setNeededBands(kWifi);
    EXPECT_EQ(s.step(2000), Band::Wifi24);
    EXPECT_EQ(s.step(9000), Band::Wifi24);
    EXPECT_EQ(s.activeMask(), kWifi);
}

TEST(ScanScheduler, BothBandsRoundRobinOnDwell) {
    ScanScheduler s;
    s.setNeededBands(kBle | kWifi);
    const Band b0 = s.step(0);
    EXPECT_EQ(s.activeMask(), static_cast<uint8_t>(b0));
    EXPECT_EQ(s.step(ScanScheduler::kDwellMs - 1), b0);
    const Band b1 = s.step(ScanScheduler::kDwellMs);
    EXPECT_NE(b1, b0);
    EXPECT_EQ(s.activeMask(), static_cast<uint8_t>(b1));
    // Next boundary is measured from the switch time (300), so 599 still b1, 600 flips back.
    EXPECT_EQ(s.step(2 * ScanScheduler::kDwellMs - 1), b1);
    EXPECT_EQ(s.step(2 * ScanScheduler::kDwellMs), b0);

    bool sawBle = false, sawWifi = false;
    ScanScheduler t;
    t.setNeededBands(kBle | kWifi);
    for (uint64_t now = 0; now < 4 * ScanScheduler::kDwellMs; now += 50) {
        const Band b = t.step(now);
        sawBle |= (b == Band::Ble);
        sawWifi |= (b == Band::Wifi24);
    }
    EXPECT_TRUE(sawBle);
    EXPECT_TRUE(sawWifi);
}

TEST(ScanScheduler, LateStepDoesNotBurstSwitch) {
    ScanScheduler s;
    s.setNeededBands(kBle | kWifi);
    const Band b0 = s.step(0);
    // A long gap switches exactly once and re-baselines at the late time.
    const Band b1 = s.step(10 * ScanScheduler::kDwellMs);
    EXPECT_NE(b1, b0);
    EXPECT_EQ(s.step(10 * ScanScheduler::kDwellMs + ScanScheduler::kDwellMs - 1), b1);
}

TEST(ScanScheduler, NoBandsNeeded) {
    ScanScheduler s;
    s.setNeededBands(0);
    s.step(0);
    EXPECT_EQ(s.activeMask(), 0);
    s.step(5000);
    EXPECT_EQ(s.activeMask(), 0);
}

TEST(ScanScheduler, IdleKeepsLastBandAndMaskChangeRebaselines) {
    ScanScheduler s;
    s.setNeededBands(kWifi);
    EXPECT_EQ(s.step(0), Band::Wifi24);
    s.setNeededBands(0);
    EXPECT_EQ(s.step(10), Band::Wifi24);  // idle returns last band
    EXPECT_EQ(s.activeMask(), 0);

    // Going to both bands: first step establishes baseline; no switch until a full dwell later.
    s.setNeededBands(kBle | kWifi);
    const Band b0 = s.step(1000);
    EXPECT_EQ(s.step(1000 + ScanScheduler::kDwellMs - 1), b0);
    EXPECT_NE(s.step(1000 + ScanScheduler::kDwellMs), b0);
}
