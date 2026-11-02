#pragma once

// Body-sensor seam. Deliberately exposes NO actuation/transmit method: Wellness can only sense.

#include <cstdint>
#include <vector>

#include "core/wellness/sample.hpp"

namespace totem::wellness {

struct ISensorSource {
    // Append samples seen since the last poll; non-blocking.
    virtual void poll(std::vector<SensorSample>& out) = 0;
    virtual ~ISensorSource() = default;
};

}  // namespace totem::wellness
