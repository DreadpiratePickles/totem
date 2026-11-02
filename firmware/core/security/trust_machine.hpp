#pragma once
#include <array>
#include <cstdint>

namespace totem::security {

enum class Trust : uint8_t { Locked, Unlocked };

// On-wrist trust state machine (arch 6.1). Starts Locked. A wrist-present signal
// unlocks; wrist removal locks IMMEDIATELY (models the <500 ms auto-lock) and
// zeroizes the session-key buffer. Transitions are idempotent.
class TrustMachine {
public:
    // Liveness signal. `now_ms` is carried for future timing (debounce/timeouts) and
    // does not drive any logic yet.
    void onWrist(bool present, uint64_t now_ms);
    Trust state() const { return state_; }
    // True when a lock transition zeroized the session keys (until cleared).
    bool zeroized() const { return zeroized_; }
    void clearZeroizedFlag() { zeroized_ = false; }

    // Test hooks to observe the simulated zeroize.
    void loadSessionKeyForTest(uint8_t fill) { sessionKey_.fill(fill); }
    bool sessionKeyAllZeroForTest() const;

private:
    Trust state_ = Trust::Locked;
    bool zeroized_ = false;
    // Sim zeroize: on hardware this is the in-RAM session key; here it is a 32-byte
    // buffer overwritten with zeros on every Unlocked -> Locked transition.
    std::array<uint8_t, 32> sessionKey_{};
};

}  // namespace totem::security
