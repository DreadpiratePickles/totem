#include "core/hal/sim_motion_hub.hpp"

namespace totem::hal {

void SimMotionHub::inject(const MotionEvent& e) { pending_.push_back(e); }

void SimMotionHub::poll(std::vector<MotionEvent>& out) {
    for (const auto& e : pending_) out.push_back(e);
    pending_.clear();
}

}  // namespace totem::hal
