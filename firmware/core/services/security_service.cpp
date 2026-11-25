#include "core/services/security_service.hpp"

#include <utility>

#include "core/security/xwing_sealer.hpp"

namespace totem {

namespace {

// Empty when unprovisioned.
std::vector<uint8_t> keyBytes(const std::optional<crypto::Key32>& k) {
    return k ? std::vector<uint8_t>(k->begin(), k->end()) : std::vector<uint8_t>{};
}

// Defensive decoders: false on a missing key or wrong type.
bool decodeBool(const ferrum::Value& args, const char* key, bool& out) {
    const ferrum::Value* v = args.get(key);
    if (!v || !v->is<bool>()) return false;
    out = v->as<bool>();
    return true;
}

}  // namespace

SecurityService::SecurityService(crypto::IEntropy& entropy, std::optional<crypto::Key32> ownerPub)
    : SecurityService(entropy, keyBytes(ownerPub)) {}

SecurityService::SecurityService(crypto::IEntropy& entropy, std::vector<uint8_t> ownerKey)
    : provisioned_(!ownerKey.empty()),
      sealer_(security::sealerForOwnerKey(ownerKey, entropy)),
      log_(*sealer_, std::move(ownerKey)) {}

void SecurityService::start(ServiceContext& ctx) {
    bus_ = &ctx.bus;
    clock_ = &ctx.board.clock();

    // Wrist presence is an ordinary liveness signal: T1. Emits security.trust only on a
    // transition; a lock transition has already zeroized the session key inside the machine.
    // Local-only: on-wrist is a local PPG/EDA sensor signal, so an External (or Confirmed)
    // source must never be able to flip trust.
    bus_->registerHandler("security.wrist", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        if (cmd.source != ferrum::Source::Local) return ferrum::CommandResult{kRejected, {}};
        bool present = false;
        if (!decodeBool(cmd.args, "present", present)) return ferrum::CommandResult{kBadArgs, {}};
        const security::Trust before = trust_.state();
        trust_.onWrist(present, clock_ ? clock_->now_ms() : 0);
        const security::Trust after = trust_.state();
        // A challenge armed while Unlocked must not survive a re-lock.
        if (after == security::Trust::Locked) {
            broker_.clear();
            // On the transition only: a heartbeat or a loose band on a locked watch must not spend a
            // segment header per record.
            if (before == security::Trust::Unlocked) log_.closeSegment();
        }
        if (after != before)
            publish_("security.trust",
                     {{"state", ferrum::Value(static_cast<int64_t>(after == security::Trust::Unlocked ? 1 : 0))}});
        return ferrum::CommandResult{0, {}};
    });

    // Enroll the re-auth credential (a PIN/chord digest). Local-only physical setup; T2. Replacing an
    // enrolled credential needs an Unlocked watch. Enrolling relocks, so the credential is required before the next unlock.
    bus_->registerHandler("security.enroll", ferrum::Tier::T2, [this](const ferrum::Command& cmd) {
        if (cmd.source != ferrum::Source::Local) return ferrum::CommandResult{kRejected, {}};
        const ferrum::Value* v = cmd.args.get("credential");
        if (!v || !v->is<ferrum::Value::Bytes>()) return ferrum::CommandResult{kBadArgs, {}};
        const auto& b = v->as<ferrum::Value::Bytes>();
        if (b.size() != 32) return ferrum::CommandResult{kBadArgs, {}};
        std::array<uint8_t, 32> digest{};
        for (size_t i = 0; i < 32; ++i) digest[i] = b[i];
        const security::Trust before = trust_.state();
        if (!trust_.enrollCredential(digest)) return ferrum::CommandResult{kRejected, {}};
        if (before == security::Trust::Unlocked && trust_.state() == security::Trust::Locked) {
            broker_.clear();
            log_.closeSegment();
            publish_("security.trust", {{"state", ferrum::Value(int64_t{0})}});
        }
        return ferrum::CommandResult{0, {}};
    });

    // Re-auth with the enrolled credential. Local-only (physical); T1. Emits security.trust{1} on
    // unlock; a failure emits security.rejected with a re-auth reason and changes nothing.
    bus_->registerHandler(
        "security.authenticate", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
            if (cmd.source != ferrum::Source::Local) return ferrum::CommandResult{kRejected, {}};
            const ferrum::Value* v = cmd.args.get("credential");
            if (!v || !v->is<ferrum::Value::Bytes>()) return ferrum::CommandResult{kBadArgs, {}};
            const auto& b = v->as<ferrum::Value::Bytes>();
            if (b.size() != 32) return ferrum::CommandResult{kBadArgs, {}};
            std::array<uint8_t, 32> digest{};
            for (size_t i = 0; i < 32; ++i) digest[i] = b[i];
            const uint64_t now = clock_ ? clock_->now_ms() : 0;
            const security::Trust before = trust_.state();
            const security::AuthResult r = trust_.authenticate(digest, now);
            if (r != security::AuthResult::Ok) {
                int reason = kReasonAuthUnavailable;
                if (r == security::AuthResult::BadCredential)
                    reason = kReasonAuthBadCredential;
                else if (r == security::AuthResult::RateLimited)
                    reason = kReasonAuthRateLimited;
                reject_(reason);
                return ferrum::CommandResult{kRejected, {}};
            }
            if (before == security::Trust::Locked && trust_.state() == security::Trust::Unlocked)
                publish_("security.trust", {{"state", ferrum::Value(int64_t{1})}});
            return ferrum::CommandResult{0, {}};
        });

    // Append-only; the device keeps only the sealed bytes. T1. Local-only: the log is the wearer's
    // own record, and an External caller must be able neither to forge entries nor to fill it.
    bus_->registerHandler("security.seal_log", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        if (cmd.source != ferrum::Source::Local) return ferrum::CommandResult{kRejected, {}};
        const ferrum::Value* v = cmd.args.get("data");
        if (!v || !v->is<ferrum::Value::Bytes>()) return ferrum::CommandResult{kBadArgs, {}};
        const auto& bytes = v->as<ferrum::Value::Bytes>();
        if (bytes.size() > kMaxLogRecord) return ferrum::CommandResult{kBadArgs, {}};
        if (!provisioned_) return ferrum::CommandResult{kNotProvisioned, {}};
        switch (log_.append(bytes)) {
            case security::SealedLog::Append::Ok: break;
            case security::SealedLog::Append::Full: return ferrum::CommandResult{kLogFull, {}};
            case security::SealedLog::Append::SealFailed: return ferrum::CommandResult{kSealFailed, {}};
        }
        publish_("security.sealed", {{"count", ferrum::Value(static_cast<int64_t>(log_.count()))}});
        return ferrum::CommandResult{0, {}};
    });

    // One-way config seal. T2: the bus refuses Source::External (403) before this runs.
    bus_->registerHandler("config.seal", ferrum::Tier::T2, [this](const ferrum::Command&) {
        cfg_.seal();
        publish_("security.config", {{"locked", ferrum::Value(true)}});
        return ferrum::CommandResult{0, {}};
    });

    // ---- Crown-hold latch -------------------------------------------------------------------

    // Arm a T3 action. T1: arming is harmless, nothing runs until a Local confirm.
    bus_->registerHandler("security.request", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        // Arming the latch is a local, on-wrist action. An External caller must not be able to
        // arm or displace a challenge (DoS / confused-deputy) even though it could never confirm.
        if (cmd.source != ferrum::Source::Local) return ferrum::CommandResult{kRejected, {}};
        const ferrum::Value* a = cmd.args.get("action");
        if (!a || !a->is<std::string>() || a->as<std::string>().empty())
            return ferrum::CommandResult{kBadArgs, {}};
        ferrum::Value actionArgs{ferrum::Value::Map{}};
        if (const ferrum::Value* av = cmd.args.get("args")) {
            if (!av->is<ferrum::Value::Map>()) return ferrum::CommandResult{kBadArgs, {}};
            actionArgs = *av;
        }
        const std::string action = a->as<std::string>();
        const uint64_t now = clock_ ? clock_->now_ms() : 0;
        const auto token = broker_.request(action, actionArgs, trust_.state(), now);
        if (!token) {
            reject_(static_cast<int>(security::ConfirmResult::Locked));
            return ferrum::CommandResult{kRejected, {}};
        }
        hasExpired_ = false;  // a fresh challenge supersedes any remembered expiry
        publish_("security.challenge",
                 {{"token", ferrum::Value(static_cast<int64_t>(*token))},
                  {"action", ferrum::Value(action)},
                  {"ttlMs", ferrum::Value(static_cast<int64_t>(broker_.remainingMs(now)))}});
        return ferrum::CommandResult{0, {}};
    });

    // The crown-hold. Local-only: Source::Local is the ONLY thing that makes this "physical".
    bus_->registerHandler("security.confirm", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        // Gate 1: source. Nothing but Local reaches broker_.confirm; the physical flag is derived
        // from this, NEVER from cmd.args.
        if (cmd.source != ferrum::Source::Local) {
            reject_(static_cast<int>(security::ConfirmResult::NotPhysical));
            return ferrum::CommandResult{kRejected, {}};
        }
        const ferrum::Value* t = cmd.args.get("token");
        if (!t || !t->is<int64_t>()) return ferrum::CommandResult{kBadArgs, {}};
        const int64_t tok = t->as<int64_t>();
        if (tok < 0 || tok > 0xFFFFFFFFLL) return ferrum::CommandResult{kBadArgs, {}};
        // Gate 2: re-check trust. The broker's confirm() takes no trust input, so a watch removed
        // between request and confirm must be stopped here.
        if (trust_.state() != security::Trust::Unlocked) {
            broker_.clear();
            reject_(static_cast<int>(security::ConfirmResult::Locked));
            return ferrum::CommandResult{kRejected, {}};
        }
        const uint32_t token = static_cast<uint32_t>(tok);
        const uint64_t now = clock_ ? clock_->now_ms() : 0;
        // A token that tick() already expired reports Expired rather than NotArmed.
        if (!broker_.armed() && hasExpired_ && token == expiredToken_) {
            reject_(static_cast<int>(security::ConfirmResult::Expired));
            return ferrum::CommandResult{kRejected, {}};
        }
        const security::ConfirmResult r = broker_.confirm(token, /*isLocalPhysical=*/true, now);
        // Re-dispatch ONLY on Committed; never on pending() alone.
        if (r != security::ConfirmResult::Committed) {
            reject_(static_cast<int>(r));
            return ferrum::CommandResult{kRejected, {}};
        }
        // Snapshot the challenge, then clear() IMMEDIATELY (double-commit guard): the broker is
        // disarmed before any action code runs, so even a re-entrant confirm cannot commit twice.
        const security::Challenge committed = *broker_.pending();
        broker_.clear();
        return confirmCommitted_(committed);
    });

    // Local-only for the same reason as security.request: an External caller must not be able to
    // disarm a challenge the wearer is about to confirm.
    bus_->registerHandler("security.cancel", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        if (cmd.source != ferrum::Source::Local) return ferrum::CommandResult{kRejected, {}};
        broker_.clear();
        return ferrum::CommandResult{0, {}};
    });

    // T3: a direct dispatch gets 202 from the bus; only the Confirmed re-dispatch reaches here.
    // Models the physical boot-time crown-hold that clears the OUI-Spy config seal.
    bus_->registerHandler("config.clear", ferrum::Tier::T3, [this](const ferrum::Command&) {
        cfg_.clearAtBoot(true);
        publish_("security.config", {{"locked", ferrum::Value(cfg_.locked())}});
        return ferrum::CommandResult{0, {}};
    });
}

// SOLE Source::Confirmed mint site. Reached only from the security.confirm handler, after a
// Source::Local confirm, an Unlocked re-check, and broker_.confirm()==Committed.
ferrum::CommandResult SecurityService::confirmCommitted_(const security::Challenge& c) {
    // Mint the one-shot ConfirmTicket here -- the sole mint site, enforced by the type system: the
    // ticket's constructor is private and friends only SecurityService -- and consume it via
    // dispatchConfirmed. The Source::Confirmed below is only a label for handlers; the authority is
    // the ticket, so a forged Confirmed Command on the bus can never reach a T3 handler.
    ferrum::ConfirmTicket ticket;
    const ferrum::CommandResult res = bus_->dispatchConfirmed(
        ferrum::Command{c.action, c.args, ferrum::Tier::T3, nonce_++, ferrum::Source::Confirmed},
        std::move(ticket));
    if (res.code != 0) {
        reject_(kReasonDispatchFailed);
        return res;
    }
    publish_("security.committed", {{"action", ferrum::Value(c.action)}});
    return res;
}

void SecurityService::tick(uint64_t now_ms) {
    const bool wasArmed = broker_.armed();
    const uint32_t tok = wasArmed ? broker_.pending()->token : 0;
    broker_.tick(now_ms);
    if (wasArmed && !broker_.armed()) {
        hasExpired_ = true;
        expiredToken_ = tok;
        reject_(static_cast<int>(security::ConfirmResult::Expired));
    }
}

void SecurityService::reject_(int reason) {
    publish_("security.rejected", {{"reason", ferrum::Value(static_cast<int64_t>(reason))}});
}

void SecurityService::publish_(const char* topic, ferrum::Value::Map data) {
    if (bus_) bus_->publish(ferrum::Event{topic, ferrum::Value(std::move(data))});
}

}  // namespace totem
