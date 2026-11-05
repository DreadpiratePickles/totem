#pragma once

// Arbiter over the one physical radio (the SX1262). It owns which radio MODE is active and routes
// polling to it; MeshService and the app talk to the radio only through here.
//
// Today there is exactly one mode in the simulator: the active IMeshStack (SimMeshAdapter in tests
// and the sim, the MeshCoreAdapter at hardware bring-up). So the arbiter is a thin, null-safe
// forwarder: it holds the active stack, hands it out via current(), and pump() polls it.
//
// HARDWARE PHASE (deferred, see docs/adr/0001-mesh-stack.md): the single SX1262 is time-shared by
// more than one mode -- the MeshCore stack and the KISS/RNode-modem passthrough are mutually
// exclusive uses of the same radio. That real arbitration (mode registration, exclusive grant,
// switching, duty-cycling) belongs with the hardware radio driver and has no second consumer to
// exercise it in the desktop sim, so it is intentionally NOT built here: adding it now would be
// scaffolding the sim never runs. The seam (setStack / current / pump) stays identical when it
// lands. Does not own the stack.

#include "core/mesh/mesh_stack.hpp"

namespace totem::mesh {

class RadioArbiter {
public:
    void setStack(IMeshStack* stack) { stack_ = stack; }

    // True once a stack is attached. Callers that may run before attachment check this first.
    bool hasCurrent() const { return stack_ != nullptr; }

    // The active stack. Precondition: hasCurrent() (otherwise this dereferences a null stack).
    IMeshStack& current() { return *stack_; }

    // Drive the active radio for one tick. A no-op when no stack is attached, so it is safe to call
    // on every main-loop iteration regardless of attach order.
    void pump();

private:
    IMeshStack* stack_ = nullptr;
};

}  // namespace totem::mesh
