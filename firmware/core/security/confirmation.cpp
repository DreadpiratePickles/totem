#include "core/security/confirmation.hpp"

namespace totem::security {

// xorshift32: NOT cryptographic (see header). State never reaches 0 because the
// seed is forced non-zero and xorshift32 maps non-zero to non-zero.
uint32_t ConfirmationBroker::nextToken() {
    uint32_t t;
    do {
        rng_ ^= rng_ << 13;
        rng_ ^= rng_ >> 17;
        rng_ ^= rng_ << 5;
        t = rng_;
    } while (t == 0 || t == lastToken_);
    lastToken_ = t;
    return t;
}

std::optional<uint32_t> ConfirmationBroker::request(const std::string& action,
                                                    const ferrum::Value& args, Trust trust,
                                                    uint64_t now_ms) {
    if (trust != Trust::Unlocked) return std::nullopt;  // Locked never arms (and does not
                                                        // disturb an existing challenge)
    const uint32_t tok = nextToken();
    challenge_ = Challenge{tok, action, args, now_ms + kWindowMs};
    armed_ = true;
    return tok;
}

ConfirmResult ConfirmationBroker::confirm(uint32_t token, bool isLocalPhysical,
                                          uint64_t now_ms) {
    if (!armed_) return ConfirmResult::NotArmed;
    if (!isLocalPhysical) return ConfirmResult::NotPhysical;
    if (token != challenge_.token) return ConfirmResult::BadToken;
    if (now_ms > challenge_.expiresAt) {
        clear();
        return ConfirmResult::Expired;
    }
    return ConfirmResult::Committed;
}

void ConfirmationBroker::tick(uint64_t now_ms) {
    if (armed_ && now_ms > challenge_.expiresAt) clear();
}

uint64_t ConfirmationBroker::remainingMs(uint64_t now_ms) const {
    if (!armed_ || now_ms >= challenge_.expiresAt) return 0;
    return challenge_.expiresAt - now_ms;
}

void ConfirmationBroker::clear() {
    armed_ = false;
    challenge_ = Challenge{};
}

}  // namespace totem::security
