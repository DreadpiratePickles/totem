#include <gtest/gtest.h>

#include "core/security/config_lock.hpp"

using totem::security::ConfigLock;

TEST(ConfigLock, StartsUnlocked) {
    ConfigLock l;
    EXPECT_FALSE(l.locked());
}

TEST(ConfigLock, SealIsOneWay) {
    ConfigLock l;
    l.seal();
    EXPECT_TRUE(l.locked());
    l.seal();  // idempotent, still locked
    EXPECT_TRUE(l.locked());
    // The only mutators are seal() and clearAtBoot(); a non-physical clear
    // cannot unseal.
    EXPECT_FALSE(l.clearAtBoot(false));
    EXPECT_TRUE(l.locked());
}

TEST(ConfigLock, ClearAtBootPhysicalUnlocks) {
    ConfigLock l;
    l.seal();
    EXPECT_TRUE(l.clearAtBoot(true));
    EXPECT_FALSE(l.locked());
}

TEST(ConfigLock, ClearAtBootNonPhysicalRefused) {
    ConfigLock l;
    l.seal();
    EXPECT_FALSE(l.clearAtBoot(false));
    EXPECT_TRUE(l.locked());
}

TEST(ConfigLock, ClearWhileUnlockedIsNoOp) {
    ConfigLock l;
    EXPECT_TRUE(l.clearAtBoot(true));
    EXPECT_FALSE(l.locked());
    EXPECT_FALSE(l.clearAtBoot(false));
    EXPECT_FALSE(l.locked());
}

TEST(ConfigLock, ResealAfterClear) {
    ConfigLock l;
    l.seal();
    ASSERT_TRUE(l.clearAtBoot(true));
    l.seal();
    EXPECT_TRUE(l.locked());
}
