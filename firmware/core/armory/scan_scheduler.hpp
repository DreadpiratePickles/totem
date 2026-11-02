#pragma once

// Armory ScanScheduler: single-radio band time-slicing (spec 4.2/4.3).
// TOTEM has ONE radio that listens to one band at a time. When submodes needing different
// bands are enabled together, the radio is round-robined between bands on a fixed dwell.
// Pure time/logic: time is injected via now_ms (no wall clock, no sleep).
//
// Rules:
//  - needed mask == 0           : idle. step() returns the last band (initially Ble) and
//                                 activeMask() == 0.
//  - exactly one band needed    : pinned; step() always returns it, never switches.
//  - Ble|Wifi24 needed          : round-robin. The first step after a mask change picks the
//                                 starting band (Ble) and sets the switch-time baseline.
//                                 It switches to the other band when
//                                 (now_ms - last_switch_ms) >= kDwellMs (>=, so exactly on
//                                 the boundary), then records now_ms as the new baseline.
//                                 A late step switches once only (no burst catch-up).

#include <cstdint>

#include "core/armory/observation.hpp"

namespace totem::armory {

class ScanScheduler {
public:
    static constexpr uint32_t kDwellMs = 300;  // dwell per band when sharing the radio

    void setNeededBands(uint8_t mask);  // union of enabled submodes' bands()
    Band step(uint64_t now_ms);         // band to listen on right now
    uint8_t activeMask() const;         // single-band bit currently active; 0 if none needed

private:
    uint8_t needed_{0};
    Band current_{Band::Ble};
    bool active_{false};        // false => idle (nothing needed)
    bool baselined_{false};     // true once the first step after a mask change has run
    uint64_t last_switch_ms_{0};
};

}  // namespace totem::armory
