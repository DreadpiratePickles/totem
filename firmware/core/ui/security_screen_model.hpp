#pragma once
// Security screen presentation model: lock state, the armed crown-hold challenge (with the
// NAMED action, so the user confirms a visible action -- confused-deputy defense), the config
// seal indicator, the sealed-record count and the last result. Pure data + bus binding -- NO
// LVGL here (so the unit test links without a display). SecurityScreenLvgl renders; this type
// only decides WHAT to show.
//
// Binding (SecurityScreenModel::onEvent) -- it consumes the EXACT ferrum::Value::Map payloads
// SecurityService publishes (see core/services/security_service.hpp; ints are int64):
//
//   topic "security.trust"      { "state": int }          0 = Locked, 1 = Unlocked
//       -> view.trust. A transition to Locked also disarms any shown challenge (the service
//          clears its broker on a lock without emitting a separate event).
//   topic "security.challenge"  { "token": int, "action": str, "ttlMs": int }
//       -> challengeArmed = true; challengeToken / challengeAction / ttlMs set.
//   topic "security.committed"  { "action": str }
//       -> challengeArmed = false; lastResult = "committed:<action>".
//   topic "security.rejected"   { "reason": int }         security::ConfirmResult 0..5, 6 = dispatch failed
//       -> challengeArmed = false; lastResult = "rejected:<reason>"; lastRejectReason = reason.
//   topic "security.config"     { "locked": bool }
//       -> configLocked.
//   topic "security.sealed"     { "count": int }
//       -> sealedCount.
//
// Unknown topics, non-map payloads, missing keys, type mismatches, out-of-range / negative
// values and an empty action are ignored, leaving the model unchanged.
#include <cstdint>
#include <string>

#include "core/bus/event.hpp"

namespace totem::ui {

struct SecurityView {
    int trust = 0;  // 0 Locked / 1 Unlocked
    bool challengeArmed = false;
    int ttlMs = 0;                // window remaining at the moment the challenge was armed
    int64_t challengeToken = 0;   // token to present to security.confirm (valid while armed)
    std::string challengeAction;  // the action the crown-hold would authorise
    bool configLocked = false;
    int sealedCount = 0;
    std::string lastResult;  // "committed:<action>" / "rejected:<reason>"
    int lastRejectReason = -1;  // -1 until a rejection is seen
};

// Short human text for a security.rejected reason code (static storage; never null).
const char* rejectReasonText(int reason);

// Subscribe onEvent to the six security.* topics; read view() each frame.
class SecurityScreenModel {
public:
    void onEvent(const ferrum::Event& e);
    const SecurityView& view() const { return view_; }

private:
    SecurityView view_;
};

}  // namespace totem::ui
