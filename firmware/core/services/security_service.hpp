#pragma once

// SecurityService: owns the Security-Vault core (TrustMachine, ConfirmationBroker, ConfigLock,
// SealedLog + its SimSealer) and exposes it on the bus. Default-constructed; start() wires it.
//
// This is the FIRST SLICE of the security.* surface (trust signal, seal-log append, config seal).
// The crown-hold latch surface (security.request / security.confirm / security.cancel and the
// Confirmed re-dispatch) is added on top of this class in the next task: it needs only broker_,
// trust_ and bus_, all of which are members here. Services never call each other directly;
// everything goes through the ferrum::Bus.
//
// Clock: security.wrist is stamped with board.clock().now_ms() (the SimBoard/IClock), captured
// as a pointer in start(). tick(now_ms) is the injected-time pipeline for the broker.
//
// Bus commands (registered in start(); args are a Value::Map). Dispatch's effective tier is
// max(cmd.tier, registered), so a caller can never lower these:
//   security.wrist   {present:bool}  T1  -> 0, or kBadArgs (400) if `present` is missing / not a bool
//   security.seal_log {data:Bytes}   T1  -> 0, or kBadArgs (400) if `data` is missing / not Bytes /
//                                          longer than kMaxLogRecord
//   config.seal      {}              T2  -> 0   (Source::External is refused 403 by the bus gate)
// Handlers never throw on bad input; a bad arg changes nothing and emits nothing.
//
// Bus events (ferrum::Value::Map; ints are int64):
//   security.trust  {state:int}     0 = Locked, 1 = Unlocked. Emitted ONLY on a transition
//                                   (an idempotent repeat of the same wrist state emits nothing).
//                                   A lock transition has already zeroized the session key.
//   security.sealed {count:int}     total sealed records after the append (1, 2, ...)
//   security.config {locked:bool}   emitted after config.seal; locked is always true
//                                   (there is no software unseal).

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/security/config_lock.hpp"
#include "core/security/confirmation.hpp"
#include "core/security/sealed_log.hpp"
#include "core/security/sim_sealer.hpp"
#include "core/security/trust_machine.hpp"
#include "core/services/service.hpp"

namespace totem {

class SecurityService final : public Service {
public:
    // Command result for malformed/missing/oversized args (nothing is changed).
    static constexpr int kBadArgs = 400;
    // Upper bound on one security.seal_log record (bounds memory from a bus caller).
    static constexpr size_t kMaxLogRecord = 4096;
    // Fixed sim owner PUBLIC key (32 bytes). The device never holds the matching private key.
    static constexpr size_t kOwnerPubKeyLen = 32;

    SecurityService();

    const char* name() override { return "security"; }
    // Stores bus + board clock, registers security.wrist / security.seal_log / config.seal.
    void start(ServiceContext& ctx) override;

    // Injected-time housekeeping. For now: expire an armed challenge (broker_.tick).
    void tick(uint64_t now_ms);

    // Read-only views (tests, UI binding, and the latch surface added next).
    security::Trust trust() const { return trust_.state(); }
    bool configLocked() const { return cfg_.locked(); }
    size_t logCount() const { return log_.count(); }
    security::ConfirmationBroker& broker() { return broker_; }
    const security::ConfirmationBroker& broker() const { return broker_; }

private:
    void publish_(const char* topic, ferrum::Value::Map data);

    ferrum::Bus* bus_ = nullptr;
    hal::IClock* clock_ = nullptr;

    security::TrustMachine trust_;
    security::ConfirmationBroker broker_;
    security::ConfigLock cfg_;
    security::SimSealer sealer_;  // must be declared before log_ (log_ holds a reference)
    security::SealedLog log_;
};

}  // namespace totem
