#include "core/security/config_lock.hpp"

namespace totem::security {

void ConfigLock::seal() { locked_ = true; }

bool ConfigLock::clearAtBoot(bool isLocalPhysical) {
    if (!isLocalPhysical) return false;  // refused, regardless of current state
    locked_ = false;                     // no-op if already unlocked
    return true;
}

}  // namespace totem::security
