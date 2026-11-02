#include "core/ui/security_screen_model.hpp"

#include <limits>
#include <optional>

namespace totem::ui {

namespace {

std::optional<int64_t> getInt(const ferrum::Event& e, const char* key) {
    const ferrum::Value* v = e.data.get(key);
    if (!v || !v->is<int64_t>()) return std::nullopt;
    return v->as<int64_t>();
}

std::optional<std::string> getStr(const ferrum::Event& e, const char* key) {
    const ferrum::Value* v = e.data.get(key);
    if (!v || !v->is<std::string>()) return std::nullopt;
    return v->as<std::string>();
}

constexpr int64_t kIntMax = std::numeric_limits<int>::max();

}  // namespace

const char* rejectReasonText(int reason) {
    switch (reason) {
        case 1: return "bad token";
        case 2: return "expired";
        case 3: return "not armed";
        case 4: return "not physical";
        case 5: return "locked";
        case 6: return "action failed";
        default: return "refused";
    }
}

void SecurityScreenModel::onEvent(const ferrum::Event& e) {
    if (!e.data.is<ferrum::Value::Map>()) return;

    if (e.topic == "security.trust") {
        auto s = getInt(e, "state");
        if (!s || (*s != 0 && *s != 1)) return;
        view_.trust = static_cast<int>(*s);
        if (view_.trust == 0) view_.challengeArmed = false;  // lock disarms (service clears broker)
    } else if (e.topic == "security.challenge") {
        auto token = getInt(e, "token");
        auto action = getStr(e, "action");
        auto ttl = getInt(e, "ttlMs");
        if (!token || !action || !ttl || action->empty() || *ttl < 0 || *ttl > kIntMax) return;
        view_.challengeArmed = true;
        view_.challengeToken = *token;
        view_.challengeAction = *action;
        view_.ttlMs = static_cast<int>(*ttl);
    } else if (e.topic == "security.committed") {
        auto action = getStr(e, "action");
        if (!action) return;
        view_.challengeArmed = false;
        view_.lastResult = "committed:" + *action;
    } else if (e.topic == "security.rejected") {
        auto reason = getInt(e, "reason");
        if (!reason || *reason < 0 || *reason > kIntMax) return;
        // Only disarm the card for reasons where the broker actually dropped the challenge
        // (Expired=2, NotArmed=3, Locked=5, DispatchFailed=6). BadToken(1) and NotPhysical(4)
        // leave the challenge armed, so keep showing it (don't desync from the service).
        const int r = static_cast<int>(*reason);
        if (r == 2 || r == 3 || r == 5 || r == 6) view_.challengeArmed = false;
        view_.lastRejectReason = r;
        view_.lastResult = "rejected:" + std::to_string(r);
    } else if (e.topic == "security.config") {
        const ferrum::Value* v = e.data.get("locked");
        if (!v || !v->is<bool>()) return;
        view_.configLocked = v->as<bool>();
    } else if (e.topic == "security.sealed") {
        auto c = getInt(e, "count");
        if (!c || *c < 0 || *c > kIntMax) return;
        view_.sealedCount = static_cast<int>(*c);
    }
    // Any other topic leaves the model unchanged.
}

}  // namespace totem::ui
