#pragma once

namespace totem::security {

// OUI-Spy one-way config seal. Once sealed, configuration cannot be changed by
// software. The ONLY way back to unlocked is clearAtBoot(true), which models the
// physical boot-time crown-hold. There is deliberately no unseal()/setLocked().
class ConfigLock {
public:
    // One-way: software can never unseal. Idempotent.
    void seal();
    // Only a Local physical boot-time crown-hold clears the seal. Returns success.
    // clearAtBoot(false) is refused (returns false, state unchanged).
    // Calling with true while already unlocked is a no-op that returns true --
    // there is nothing to clear.
    bool clearAtBoot(bool isLocalPhysical);
    bool locked() const { return locked_; }

private:
    bool locked_ = false;
};

}  // namespace totem::security
