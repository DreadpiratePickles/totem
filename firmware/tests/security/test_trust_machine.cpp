#include <gtest/gtest.h>

#include <array>

#include "core/security/trust_machine.hpp"

using totem::security::AuthResult;
using totem::security::Trust;
using totem::security::TrustMachine;

namespace {
std::array<uint8_t, 32> digestOf(uint8_t fill) {
    std::array<uint8_t, 32> d{};
    d.fill(fill);
    return d;
}
}  // namespace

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

// ---- Re-authentication (defeats "on-wrist == owner") ----------------------------------------

TEST(TrustMachine, EnrolledPresenceDoesNotUnlock) {
    TrustMachine t;
    t.enrollCredential(digestOf(0x42));
    t.onWrist(true, 100);
    EXPECT_EQ(t.state(), Trust::Locked);  // a thief donning the watch stays Locked
    EXPECT_TRUE(t.awaitingAuth());
}

TEST(TrustMachine, EnrolledAuthenticateUnlocks) {
    TrustMachine t;
    t.enrollCredential(digestOf(0x42));
    t.onWrist(true, 100);
    EXPECT_EQ(t.authenticate(digestOf(0x42), 101), AuthResult::Ok);
    EXPECT_EQ(t.state(), Trust::Unlocked);
    EXPECT_FALSE(t.awaitingAuth());
}

TEST(TrustMachine, AuthenticateRequiresPresence) {
    TrustMachine t;
    t.enrollCredential(digestOf(0x42));
    EXPECT_EQ(t.authenticate(digestOf(0x42), 100), AuthResult::NotPresent);
    EXPECT_EQ(t.state(), Trust::Locked);
}

TEST(TrustMachine, WrongCredentialKeepsLocked) {
    TrustMachine t;
    t.enrollCredential(digestOf(0x42));
    t.onWrist(true, 100);
    EXPECT_EQ(t.authenticate(digestOf(0x43), 101), AuthResult::BadCredential);
    EXPECT_EQ(t.state(), Trust::Locked);
}

TEST(TrustMachine, RateLimitsAfterMaxAttemptsThenRecovers) {
    TrustMachine t;
    t.enrollCredential(digestOf(0x42));
    t.onWrist(true, 100);
    for (int i = 0; i < TrustMachine::kMaxAttempts - 1; ++i)
        EXPECT_EQ(t.authenticate(digestOf(0x43), 100), AuthResult::BadCredential);
    EXPECT_EQ(t.authenticate(digestOf(0x43), 100), AuthResult::RateLimited);  // trips cooldown
    // During cooldown even the CORRECT credential is refused.
    EXPECT_EQ(t.authenticate(digestOf(0x42), 100 + TrustMachine::kCooldownMs - 1),
              AuthResult::RateLimited);
    EXPECT_EQ(t.state(), Trust::Locked);
    // After cooldown the correct credential unlocks.
    EXPECT_EQ(t.authenticate(digestOf(0x42), 100 + TrustMachine::kCooldownMs), AuthResult::Ok);
    EXPECT_EQ(t.state(), Trust::Unlocked);
}

TEST(TrustMachine, WristOffRequiresReauth) {
    TrustMachine t;
    t.enrollCredential(digestOf(0x42));
    t.onWrist(true, 100);
    ASSERT_EQ(t.authenticate(digestOf(0x42), 101), AuthResult::Ok);
    t.onWrist(false, 200);  // removed -> locked + zeroized
    EXPECT_EQ(t.state(), Trust::Locked);
    EXPECT_TRUE(t.zeroized());
    t.onWrist(true, 300);  // re-donned -> does NOT auto-unlock
    EXPECT_EQ(t.state(), Trust::Locked);
    EXPECT_EQ(t.authenticate(digestOf(0x42), 301), AuthResult::Ok);
    EXPECT_EQ(t.state(), Trust::Unlocked);
}

TEST(TrustMachine, EnrollWhileUnlockedRelocks) {
    TrustMachine t;
    t.onWrist(true, 100);  // unenrolled -> unlocked
    ASSERT_EQ(t.state(), Trust::Unlocked);
    t.enrollCredential(digestOf(0x42));  // enrolling drops the unlock
    EXPECT_EQ(t.state(), Trust::Locked);
    EXPECT_EQ(t.authenticate(digestOf(0x42), 101), AuthResult::Ok);
}

TEST(TrustMachine, UnenrolledAuthenticateIsNotEnrolled) {
    TrustMachine t;
    t.onWrist(true, 100);
    EXPECT_EQ(t.authenticate(digestOf(0x42), 101), AuthResult::NotEnrolled);
}

TEST(TrustMachine, AnEnrolledCredentialIsReplacedOnlyWhileUnlocked) {
    TrustMachine t;
    EXPECT_TRUE(t.enrollCredential(digestOf(0x42)));
    t.onWrist(true, 100);
    EXPECT_FALSE(t.enrollCredential(digestOf(0x43)));  // locked: no takeover
    EXPECT_EQ(t.authenticate(digestOf(0x43), 110), AuthResult::BadCredential);
    EXPECT_EQ(t.authenticate(digestOf(0x42), 120), AuthResult::Ok);
    EXPECT_TRUE(t.enrollCredential(digestOf(0x43)));
    EXPECT_EQ(t.state(), Trust::Locked);
    EXPECT_EQ(t.authenticate(digestOf(0x43), 130), AuthResult::Ok);
}

TEST(TrustMachine, EnrollDoesNotClearALockout) {
    TrustMachine t;
    t.enrollCredential(digestOf(0x42));
    t.onWrist(true, 100);
    for (int i = 0; i < TrustMachine::kMaxAttempts; ++i) t.authenticate(digestOf(0x01), 200);
    EXPECT_FALSE(t.enrollCredential(digestOf(0x43)));
    EXPECT_EQ(t.authenticate(digestOf(0x42), 300), AuthResult::RateLimited);
}
