#pragma once
#include <cstdint>
#include <optional>
#include <string>

#include "core/bus/value.hpp"
#include "core/security/trust_machine.hpp"

namespace totem::security {

struct Challenge {
    uint32_t token;
    std::string action;
    ferrum::Value args;
    uint64_t expiresAt;
};

enum class ConfirmResult : uint8_t { Committed, BadToken, Expired, NotArmed, NotPhysical, Locked };

// Crown-hold 2-phase-commit latch (arch 6.3). A T3 action is first ARMED via
// request() as a timed Challenge, then COMMITTED only by confirm() carrying the
// matching token from a Local physical crown-hold inside the window.
//
// - One challenge is armed at a time; a second request() replaces the first.
// - request() requires Trust::Unlocked; otherwise nothing is armed.
// - confirm() never commits unless isLocalPhysical is true. A remote/bus/external
//   confirm is rejected with NotPhysical regardless of token or timing.
// - Time is injected (now_ms); there is no wall clock. A challenge is valid while
//   now_ms <= expiresAt (= request time + kWindowMs).
// - ConfirmResult::Locked is reserved for the SecurityService layer (confirm()
//   itself takes no trust input); the broker does not return it.
//
// TOKEN SCHEME - NOT CRYPTOGRAPHIC: tokens come from a seedable xorshift32
// generator (deterministic, non-zero, never equal to the previous token). They are
// a correlation/anti-stale-confirm handle only, NOT a secret and NOT a CSPRNG
// output. Security rests on the physical-crown requirement, not token
// unguessability. A hardware TRNG-backed token is a hardware-phase concern.
class ConfirmationBroker {
public:
    static constexpr uint64_t kWindowMs = 10000;  // arming window

    explicit ConfirmationBroker(uint32_t seed = 0x9E3779B9u) : rng_(seed ? seed : 0x9E3779B9u) {}

    // Arm a challenge for a T3 action. Requires Trust::Unlocked (else nullopt, not
    // armed). Replaces any currently-armed challenge. Returns the minted token.
    std::optional<uint32_t> request(const std::string& action, const ferrum::Value& args,
                                    Trust trust, uint64_t now_ms);
    // The physical crown-hold. isLocalPhysical MUST be true. On a matching, unexpired
    // token while armed -> Committed (pending() then returns the challenge for the
    // caller to re-dispatch, until clear()).
    ConfirmResult confirm(uint32_t token, bool isLocalPhysical, uint64_t now_ms);
    void tick(uint64_t now_ms);  // expire an armed challenge past its window
    bool armed() const { return armed_; }
    uint64_t remainingMs(uint64_t now_ms) const;  // 0 if not armed or expired
    const Challenge* pending() const { return armed_ ? &challenge_ : nullptr; }
    void clear();

private:
    uint32_t nextToken();

    uint32_t rng_;
    uint32_t lastToken_ = 0;
    bool armed_ = false;
    Challenge challenge_{};
};

}  // namespace totem::security
