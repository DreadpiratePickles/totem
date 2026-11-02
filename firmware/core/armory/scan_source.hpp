#pragma once

// Passive scan seam. Deliberately exposes NO transmit method: the Armory can only listen.

#include <cstdint>
#include <vector>

#include "core/armory/observation.hpp"

namespace totem::armory {

struct IScanSource {
    // Append observations seen since the last poll; non-blocking.
    virtual void poll(std::vector<Observation>& out) = 0;
    // Which Band bits the radio is currently tuned to.
    virtual void setActiveBands(uint8_t mask) = 0;
    virtual ~IScanSource() = default;
};

}  // namespace totem::armory
