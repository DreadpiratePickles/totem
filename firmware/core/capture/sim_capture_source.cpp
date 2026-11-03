#include "core/capture/sim_capture_source.hpp"

#include <utility>

namespace totem::capture {

void SimCaptureSource::inject(const CapturedFrame& frame) { pending_.push_back(frame); }

void SimCaptureSource::poll(std::vector<CapturedFrame>& out) {
    for (auto& f : pending_) {
        out.push_back(std::move(f));
    }
    pending_.clear();
}

}  // namespace totem::capture
