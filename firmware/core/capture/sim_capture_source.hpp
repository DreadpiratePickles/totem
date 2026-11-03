#pragma once

// In-memory ICaptureSource for host tests and the simulator: no radio. inject() enqueues
// frames; poll() drains the FIFO in insertion order.

#include <deque>
#include <vector>

#include "core/capture/capture_source.hpp"

namespace totem::capture {

class SimCaptureSource : public ICaptureSource {
public:
    void inject(const CapturedFrame& frame);
    void poll(std::vector<CapturedFrame>& out) override;

private:
    std::deque<CapturedFrame> pending_;
};

}  // namespace totem::capture
