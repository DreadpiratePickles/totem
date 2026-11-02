#include "core/services/security_service.hpp"

#include <utility>

namespace totem {

namespace {

// Fixed sim owner public key. NOT a real key; the real owner key is provisioned in the
// hardware/crypto phase. Only the public half ever exists on-device.
std::vector<uint8_t> simOwnerPubKey() {
    std::vector<uint8_t> k(SecurityService::kOwnerPubKeyLen);
    for (size_t i = 0; i < k.size(); ++i) k[i] = static_cast<uint8_t>(0xA0 + i);
    return k;
}

// Defensive decoders: false on a missing key or wrong type.
bool decodeBool(const ferrum::Value& args, const char* key, bool& out) {
    const ferrum::Value* v = args.get(key);
    if (!v || !v->is<bool>()) return false;
    out = v->as<bool>();
    return true;
}

}  // namespace

SecurityService::SecurityService() : log_(sealer_, simOwnerPubKey()) {}

void SecurityService::start(ServiceContext& ctx) {
    bus_ = &ctx.bus;
    clock_ = &ctx.board.clock();

    // Wrist presence is an ordinary liveness signal: T1. Emits security.trust only on a
    // transition; a lock transition has already zeroized the session key inside the machine.
    bus_->registerHandler("security.wrist", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        bool present = false;
        if (!decodeBool(cmd.args, "present", present)) return ferrum::CommandResult{kBadArgs, {}};
        const security::Trust before = trust_.state();
        trust_.onWrist(present, clock_ ? clock_->now_ms() : 0);
        const security::Trust after = trust_.state();
        if (after != before)
            publish_("security.trust",
                     {{"state", ferrum::Value(static_cast<int64_t>(after == security::Trust::Unlocked ? 1 : 0))}});
        return ferrum::CommandResult{0, {}};
    });

    // Append-only; the device keeps only the sealed bytes. T1.
    bus_->registerHandler("security.seal_log", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        const ferrum::Value* v = cmd.args.get("data");
        if (!v || !v->is<ferrum::Value::Bytes>()) return ferrum::CommandResult{kBadArgs, {}};
        const auto& bytes = v->as<ferrum::Value::Bytes>();
        if (bytes.size() > kMaxLogRecord) return ferrum::CommandResult{kBadArgs, {}};
        log_.append(bytes);
        publish_("security.sealed", {{"count", ferrum::Value(static_cast<int64_t>(log_.count()))}});
        return ferrum::CommandResult{0, {}};
    });

    // One-way config seal. T2: the bus refuses Source::External (403) before this runs.
    bus_->registerHandler("config.seal", ferrum::Tier::T2, [this](const ferrum::Command&) {
        cfg_.seal();
        publish_("security.config", {{"locked", ferrum::Value(true)}});
        return ferrum::CommandResult{0, {}};
    });
}

void SecurityService::tick(uint64_t now_ms) { broker_.tick(now_ms); }

void SecurityService::publish_(const char* topic, ferrum::Value::Map data) {
    if (bus_) bus_->publish(ferrum::Event{topic, ferrum::Value(std::move(data))});
}

}  // namespace totem
