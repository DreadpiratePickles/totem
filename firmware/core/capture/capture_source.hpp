#pragma once

// Port for raw-frame capture. Read-only: there is deliberately NO transmit method.

#include <vector>

#include "core/capture/captured_frame.hpp"

namespace totem::capture {

struct ICaptureSource {
    // Append frames captured since the last poll; non-blocking.
    virtual void poll(std::vector<CapturedFrame>& out) = 0;
    virtual ~ICaptureSource() = default;
};

}  // namespace totem::capture
