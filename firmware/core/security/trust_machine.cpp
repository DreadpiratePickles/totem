#include "core/security/trust_machine.hpp"

#include <cstddef>

#include "core/crypto/primitives.hpp"

namespace totem::security {

void TrustMachine::lockAndZeroize_() {
    state_ = Trust::Locked;
    // volatile write loop so the zeroize is not optimized away.
    volatile uint8_t* p = sessionKey_.data();
    for (size_t i = 0; i < sessionKey_.size(); ++i) p[i] = 0;
    zeroized_ = true;
}

bool TrustMachine::enrollCredential(const std::array<uint8_t, 32>& digest) {
    if (enrolled_ && state_ != Trust::Unlocked) return false;
    credential_ = digest;
    enrolled_ = true;
    failedAttempts_ = 0;
    lockedOutUntil_ = 0;
    // The new credential must be required: drop any current unlock.
    if (state_ == Trust::Unlocked) lockAndZeroize_();
    return true;
}

void TrustMachine::onWrist(bool present, uint64_t /*now_ms*/) {
    if (present) {
        present_ = true;
        // Presence unlocks ONLY in the pre-enrollment (setup) posture. Once enrolled, the watch
        // is present-but-awaiting-auth and stays Locked until authenticate() succeeds.
        if (!enrolled_ && state_ == Trust::Locked) state_ = Trust::Unlocked;
        return;
    }
    present_ = false;
    if (state_ == Trust::Unlocked) lockAndZeroize_();
}

AuthResult TrustMachine::authenticate(const std::array<uint8_t, 32>& digest, uint64_t now_ms) {
    if (!enrolled_) return AuthResult::NotEnrolled;
    if (!present_) return AuthResult::NotPresent;
    if (now_ms < lockedOutUntil_) return AuthResult::RateLimited;
    if (crypto::equal32(digest, credential_)) {
        failedAttempts_ = 0;
        state_ = Trust::Unlocked;
        return AuthResult::Ok;
    }
    if (++failedAttempts_ >= kMaxAttempts) {
        failedAttempts_ = 0;
        lockedOutUntil_ = now_ms + kCooldownMs;
        return AuthResult::RateLimited;
    }
    return AuthResult::BadCredential;
}

bool TrustMachine::sessionKeyAllZeroForTest() const {
    for (uint8_t b : sessionKey_)
        if (b != 0) return false;
    return true;
}

}  // namespace totem::security
