#pragma once

// The detection-engine seam: every Armory submode implements IDetectorSubmode. Submodes
// operate purely on observations -> sink (no bus, no dispatch, no transmit); the Armory
// service wires them to the bus.

#include <cstdint>

#include "core/armory/detection.hpp"
#include "core/armory/observation.hpp"

namespace totem::armory {

struct IDetectorSubmode {
    virtual Submode id() const = 0;
    virtual uint8_t bands() const = 0;  // Band bitmask this submode needs
    virtual void onObservation(const Observation&, DetectSink&) = 0;
    virtual void tick(uint64_t now_ms, DetectSink&) = 0;  // proximity cadence / entry expiry
    virtual ~IDetectorSubmode() = default;
};

}  // namespace totem::armory
