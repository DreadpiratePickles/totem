#pragma once
// Input plugin seam. UiEvent is the single, device-agnostic input vocabulary the UI
// consumes; IInputSource is how any input device feeds it.
//
// The built-in crown + touch are handled by InputService itself. A future EMG band or
// voice recognizer implements IInputSource and is registered with
// InputService::addSource() -- no UI or service change required.
#include <vector>

#include "core/hal/hal.hpp"  // totem::Point (reused, not redefined)

namespace totem {

struct UiEvent {
    enum Kind { CrownRotate, CrownPress, Touch } kind;
    int delta;  // crown ticks for CrownRotate; 0 otherwise
    Point at;   // touch location for Touch; {0,0} otherwise
};

namespace hal {

struct IInputSource {
    // Append any UiEvents produced since the last poll to `out` (in the source's own
    // order). Must not block.
    virtual void poll(std::vector<UiEvent>& out) = 0;
    virtual ~IInputSource() = default;
};

}  // namespace hal
}  // namespace totem
