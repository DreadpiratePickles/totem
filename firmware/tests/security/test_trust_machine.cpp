#include <gtest/gtest.h>

#include "core/security/trust_machine.hpp"

using totem::security::Trust;
using totem::security::TrustMachine;

TEST(TrustMachine, StartsLocked) {
    TrustMachine t;
    EXPECT_EQ(t.state(), Trust::Locked);
    EXPECT_FALSE(t.zeroized());
}

TEST(TrustMachine, WristPresentUnlocks) {
    TrustMachine t;
    t.onWrist(true, 100);
    EXPECT_EQ(t.state(), Trust::Unlocked);
    EXPECT_FALSE(t.zeroized());
}

TEST(TrustMachine, RemovalLocksAndZeroizes) {
    TrustMachine t;
    t.onWrist(true, 100);
    ASSERT_EQ(t.state(), Trust::Unlocked);
    t.onWrist(false, 101);  // immediate: no debounce window
    EXPECT_EQ(t.state(), Trust::Locked);
    EXPECT_TRUE(t.zeroized());
    t.clearZeroizedFlag();
    EXPECT_FALSE(t.zeroized());
    EXPECT_EQ(t.state(), Trust::Locked);
}

TEST(TrustMachine, RepeatedPresentIdempotent) {
    TrustMachine t;
    t.onWrist(true, 100);
    t.onWrist(true, 200);
    EXPECT_EQ(t.state(), Trust::Unlocked);
    EXPECT_FALSE(t.zeroized());
}

TEST(TrustMachine, RepeatedAbsentWhileLockedIdempotent) {
    TrustMachine t;
    t.onWrist(false, 100);
    t.onWrist(false, 200);
    EXPECT_EQ(t.state(), Trust::Locked);
    EXPECT_FALSE(t.zeroized());
}

TEST(TrustMachine, RemovalZeroizesSessionKeyBuffer) {
    TrustMachine t;
    t.onWrist(true, 100);
    t.loadSessionKeyForTest(0xAB);
    EXPECT_FALSE(t.sessionKeyAllZeroForTest());
    t.onWrist(false, 150);
    EXPECT_TRUE(t.sessionKeyAllZeroForTest());
}
