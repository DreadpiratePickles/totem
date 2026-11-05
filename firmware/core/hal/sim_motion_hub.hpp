#pragma once

// In-memory IMotionHub for host tests and the simulator: no hardware hub. inject() enqueues
// events; poll() drains them all in FIFO order. Mirrors SimSensorSource/SimScanSource.

#include <deque>
#include <vector>

#include "core/hal/motion_hub.hpp"

namespace totem::hal {

class SimMotionHub : public IMotionHub {
public:
    void inject(const MotionEvent& e);
    void poll(std::vector<MotionEvent>& out) override;

private:
    std::deque<MotionEvent> pending_;
};

}  // namespace totem::hal
