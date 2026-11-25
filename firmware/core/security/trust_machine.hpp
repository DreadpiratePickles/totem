#pragma once
#include <array>
#include <cstdint>

namespace totem::security {

enum class Trust : uint8_t { Locked, Unlocked };

// Outcome of an authenticate() attempt.
enum class AuthResult : uint8_t { Ok, NotPresent, NotEnrolled, BadCredential, RateLimited };

// On-wrist trust state machine (arch 6.1) with re-authentication.
//
// Wrist removal locks IMMEDIATELY (models the <500 ms auto-lock) and zeroizes the session-key
// buffer. Transitions are idempotent.
//
// Re-auth (defeats "on-wrist == owner"): once a credential is enrolled, wrist PRESENCE alone no
// longer unlocks -- a thief who dons the watch stays Locked. Unlocking then requires
// authenticate() with the enrolled credential while present, and is rate-limited after repeated
// failures. Until a credential is enrolled (first-boot / setup), presence unlocks as before, so
// existing non-enrolled flows are unchanged. Every wrist removal requires re-auth to unlock again.
class TrustMachine {
public:
    static constexpr int kMaxAttempts = 5;          // consecutive failures before a cooldown
    static constexpr uint64_t kCooldownMs = 30000;  // lockout window after too many failures

    // Enroll the re-auth credential digest (e.g. BLAKE2b of a PIN/chord). Enables the secure posture
    // and relocks, so the new credential is required before the next unlock. Replacing an enrolled
    // credential is refused (false, nothing changed) unless Unlocked: otherwise whoever picks up a
    // locked watch could set their own and clear the lockout.
    bool enrollCredential(const std::array<uint8_t, 32>& digest);
    bool enrolled() const { return enrolled_; }

    // Liveness signal. Presence unlocks ONLY when no credential is enrolled; when enrolled it
    // marks the watch present-but-awaiting-auth. Removal locks + zeroizes. `now_ms` is carried
    // for the authenticate() rate limiter.
    void onWrist(bool present, uint64_t now_ms);

    // Re-auth attempt. Requires enrolled + present; constant-time credential compare; rate-limited
    // (after kMaxAttempts consecutive failures, refused until kCooldownMs elapses). Only a correct
    // credential, while present, moves Locked -> Unlocked.
    AuthResult authenticate(const std::array<uint8_t, 32>& digest, uint64_t now_ms);

    Trust state() const { return state_; }
    bool present() const { return present_; }
    bool awaitingAuth() const { return enrolled_ && present_ && state_ == Trust::Locked; }

    // True when a lock transition zeroized the session keys (until cleared).
    bool zeroized() const { return zeroized_; }
    void clearZeroizedFlag() { zeroized_ = false; }

    // Test hooks to observe the simulated zeroize.
    void loadSessionKeyForTest(uint8_t fill) { sessionKey_.fill(fill); }
    bool sessionKeyAllZeroForTest() const;

private:
    void lockAndZeroize_();

    Trust state_ = Trust::Locked;
    bool present_ = false;
    bool zeroized_ = false;
    bool enrolled_ = false;
    std::array<uint8_t, 32> credential_{};
    int failedAttempts_ = 0;
    uint64_t lockedOutUntil_ = 0;
    // Sim zeroize: on hardware this is the in-RAM session key; here it is a 32-byte buffer
    // overwritten with zeros on every Unlocked -> Locked transition.
    std::array<uint8_t, 32> sessionKey_{};
};

}  // namespace totem::security
