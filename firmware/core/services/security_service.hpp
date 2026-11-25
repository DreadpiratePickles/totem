#pragma once

// SecurityService: owns the Security-Vault core (TrustMachine, ConfirmationBroker, ConfigLock,
// SealedLog + its sealer) and exposes it on the bus. Constructed with an entropy source and the
// owner's public key; start() wires it. Without an owner key nothing can be sealed (409).
//
// Surface: trust signal, seal-log append, config seal, and the crown-hold LATCH
// (security.request / security.confirm / security.cancel + the Source::Confirmed re-dispatch).
// Services never call each other directly; everything goes through the ferrum::Bus.
//
// THE LATCH (spec 6.3): a T3 action can never run by direct dispatch (the bus answers 202). It
// runs only if (1) security.request{action,args} armed a challenge while Unlocked, then (2) a
// security.confirm{token} arrived as Source::Local (the physical crown-hold) inside the window
// while STILL Unlocked, and the broker returned Committed. Only then does this service re-dispatch
// the action via Bus::dispatchConfirmed with a freshly-minted ConfirmTicket. confirmCommitted_ is
// the ONLY place a ConfirmTicket is minted (its private ctor friends only SecurityService), so a
// forged Source::Confirmed Command on the bus can never run a T3 action.
//
// Clock: security.wrist is stamped with board.clock().now_ms() (the SimBoard/IClock), captured
// as a pointer in start(). tick(now_ms) is the injected-time pipeline for the broker.
//
// Bus commands (registered in start(); args are a Value::Map). Dispatch's effective tier is
// max(cmd.tier, registered), so a caller can never lower these:
//   security.wrist   {present:bool}  T1  -> 0, or kBadArgs (400) if `present` is missing / not a bool
//   security.enroll  {credential:Bytes(32)}  T2  Local-only -> 0; sets the re-auth credential and
//                                          relocks. kBadArgs if missing / not 32 bytes.
//   security.authenticate {credential:Bytes(32)}  T1  Local-only -> 0 and emits security.trust{1}
//                                          on unlock; kRejected (security.rejected 7/8/9) on bad
//                                          credential / rate-limit / unavailable; kBadArgs on bad arg.
//   security.seal_log {data:Bytes}   T1  Local-only. -> 0, or kBadArgs (400) if `data` is missing /
//                                          not Bytes / longer than kMaxLogRecord; kNotProvisioned
//                                          (409) with no owner key; kSealFailed (500) if entropy is
//                                          not ready or the owner key is unusable; kLogFull (507).
//   config.seal      {}              T2  -> 0   (Source::External is refused 403 by the bus gate)
//   security.request {action:str, args:map?}  T1 -> 0 (armed, emits security.challenge),
//                                          kBadArgs (missing/empty action, non-map args),
//                                          kRejected (Locked: nothing armed, emits security.rejected)
//   security.confirm {token:int}     T1  Local-only. -> the re-dispatched action's own result code
//                                          (0 on success) when Committed; kBadArgs on a bad token
//                                          arg; kRejected otherwise (emits security.rejected).
//   security.cancel  {}              T1  Local-only. -> 0 (clears any armed challenge)
//   config.clear     {}              T3  -> 0. Runs ONLY via a Confirmed re-dispatch (direct = 202).
//   security.wrist is Local-only: any other source gets kRejected and changes nothing.
// Handlers never throw on bad input; a bad arg changes nothing and emits nothing.
//
// Bus events (ferrum::Value::Map; ints are int64):
//   security.trust  {state:int}     0 = Locked, 1 = Unlocked. Emitted ONLY on a transition
//                                   (an idempotent repeat of the same wrist state emits nothing).
//                                   A lock transition has already zeroized the session key and
//                                   closed the sealed log's open segment (its key is wiped).
//   security.sealed {count:int}     total sealed records after the append (1, 2, ...)
//   security.config {locked:bool}   emitted after config.seal; locked is always true
//                                   (there is no software unseal). Also emitted after a
//                                   committed config.clear with locked:false.
//   security.challenge {token:int, action:str, ttlMs:int}   a challenge was armed
//   security.committed {action:str}   the confirmed action was re-dispatched and succeeded
//   security.rejected  {reason:int}   see the reason-code mapping below
//
// security.rejected reason codes (ints). 0..5 are exactly security::ConfirmResult's values:
//   0 Committed (never emitted as a rejection)   3 NotArmed (nothing armed / already cleared)
//   1 BadToken (token mismatch)                  4 NotPhysical (confirm was not Source::Local)
//   2 Expired (window elapsed; emitted by tick   5 Locked (watch off-wrist at request/confirm,
//     once, and for a confirm of the just-expired     or a request while Locked)
//     token)                                    6 DispatchFailed (committed, but the
//                                                 re-dispatched action returned non-zero)
//   7 AuthBadCredential   8 AuthRateLimited   9 AuthUnavailable (not present / not enrolled)

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "core/crypto/entropy.hpp"
#include "core/crypto/primitives.hpp"
#include "core/security/config_lock.hpp"
#include "core/security/confirmation.hpp"
#include "core/security/sealed_log.hpp"
#include "core/security/sealer.hpp"
#include "core/security/trust_machine.hpp"
#include "core/services/service.hpp"

namespace totem {

class SecurityService final : public Service {
public:
    // Command result for malformed/missing/oversized args (nothing is changed).
    static constexpr int kBadArgs = 400;
    // Command result for a refused latch/wrist command (reason is in the security.rejected event).
    static constexpr int kRejected = 403;
    // security.rejected reason for "committed but the re-dispatched action failed" (> ConfirmResult).
    static constexpr int kReasonDispatchFailed = 6;
    // security.rejected reasons for re-auth failures.
    static constexpr int kReasonAuthBadCredential = 7;
    static constexpr int kReasonAuthRateLimited = 8;
    static constexpr int kReasonAuthUnavailable = 9;  // not present / not enrolled
    // Upper bound on one security.seal_log record (bounds memory from a bus caller).
    static constexpr size_t kMaxLogRecord = 4096;
    // security.seal_log results.
    static constexpr int kNotProvisioned = 409;
    static constexpr int kSealFailed = 500;
    static constexpr int kLogFull = 507;

    // `ownerPub` is the owner's X25519 PUBLIC key; the device never holds the private half.
    // `entropy` must outlive the service.
    SecurityService(crypto::IEntropy& entropy, std::optional<crypto::Key32> ownerPub);
    // The owner's public key as provisioned; its length chooses the sealing profile: 32 bytes X25519
    // (0x01), 1216 bytes X-Wing (0x02). Empty means unprovisioned (409). Any other length is refused
    // when sealing (500) and stores nothing.
    SecurityService(crypto::IEntropy& entropy, std::vector<uint8_t> ownerKey);
    // Non-copyable/movable: log_ holds a reference to this object's own sealer.
    SecurityService(const SecurityService&) = delete;
    SecurityService& operator=(const SecurityService&) = delete;

    const char* name() override { return "security"; }
    // Stores bus + board clock, registers security.wrist / security.seal_log / config.seal.
    void start(ServiceContext& ctx) override;

    // Injected-time housekeeping; call EVERY cycle. Expires an armed challenge past its window and
    // emits security.rejected{Expired} once when it does.
    void tick(uint64_t now_ms);

    // Read-only views (tests, UI binding, and the latch surface added next).
    security::Trust trust() const { return trust_.state(); }
    bool configLocked() const { return cfg_.locked(); }
    size_t logCount() const { return log_.count(); }
    security::ConfirmationBroker& broker() { return broker_; }
    const security::ConfirmationBroker& broker() const { return broker_; }

private:
    void publish_(const char* topic, ferrum::Value::Map data);
    void reject_(int reason);
    // Re-dispatches a committed challenge via Bus::dispatchConfirmed with a freshly-minted
    // ConfirmTicket. The sole ConfirmTicket mint site (its ctor friends only this class).
    ferrum::CommandResult confirmCommitted_(const security::Challenge& c);

    ferrum::Bus* bus_ = nullptr;
    hal::IClock* clock_ = nullptr;
    uint32_t nonce_ = 1;
    bool hasExpired_ = false;      // last challenge expired via tick(); lets a late confirm say Expired
    uint32_t expiredToken_ = 0;

    security::TrustMachine trust_;
    security::ConfirmationBroker broker_;
    security::ConfigLock cfg_;
    bool provisioned_;
    std::unique_ptr<security::ISealer> sealer_;  // must be declared before log_ (log_ holds a reference)
    security::SealedLog log_;
};

}  // namespace totem
