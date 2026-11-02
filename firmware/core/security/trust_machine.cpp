#include "core/security/trust_machine.hpp"

#include <cstddef>

namespace totem::security {

void TrustMachine::onWrist(bool present, uint64_t /*now_ms*/) {
    if (present) {
        if (state_ == Trust::Locked) state_ = Trust::Unlocked;
        return;
    }
    if (state_ == Trust::Unlocked) {
        state_ = Trust::Locked;
        // volatile write loop so the zeroize is not optimized away.
        volatile uint8_t* p = sessionKey_.data();
        for (size_t i = 0; i < sessionKey_.size(); ++i) p[i] = 0;
        zeroized_ = true;
    }
}

bool TrustMachine::sessionKeyAllZeroForTest() const {
    for (uint8_t b : sessionKey_)
        if (b != 0) return false;
    return true;
}

}  // namespace totem::security
