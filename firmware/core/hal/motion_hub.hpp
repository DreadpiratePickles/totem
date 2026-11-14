#pragma once

// Smart-sensor-hub seam (BHI260AP / BHI360 class). The hub classifies motion on-chip and
// emits events, so the MCU can sleep instead of polling raw accel. Defined here in R2; the
// fall/gait consumer migration onto it is R4. Like the other sensing seams it is event/FIFO
// and exposes NO actuation/transmit method.

#include <cstdint>
#include <vector>

namespace totem::hal {

enum class MotionKind : uint8_t {
    Step,            // one or more steps happened; count in MotionEvent::count
    ActivityStill,   // activity-classification changes
    ActivityWalk,
    ActivityRun,
    ActivityVehicle,
    WristRaise,      // wake gesture
    Glance,          // look-at-watch, same wake class as a raise
    Pickup,
    SignificantMotion,
    Rep,             // self-learned repetition; count in MotionEvent::count
    SwimLap,         // one pool length; count in MotionEvent::count
    Pdr,             // pedestrian dead-reckoning step, centimetres in count
    FallCandidate,   // impact that passed the hub pre-trigger; host confirms (R4)
};

struct MotionEvent {
    MotionKind kind;
    uint64_t t_ms;
    uint32_t count = 0;      // steps, for Step; 0 otherwise
    int16_t magMilliG = 0;   // peak |a|, for FallCandidate; 0 otherwise
};

struct IMotionHub {
    // Append hub events produced since the last poll, in FIFO order; must not block.
    virtual void poll(std::vector<MotionEvent>& out) = 0;
    virtual ~IMotionHub() = default;
};

}  // namespace totem::hal
