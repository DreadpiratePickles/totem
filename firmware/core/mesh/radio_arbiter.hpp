#pragma once

// Thin arbiter over the active IMeshStack. Exists so alternate radio modes (RNode,
// Armory sub-GHz) can later slot in without reworking MeshService. Does not own the stack.

#include "core/mesh/mesh_stack.hpp"

namespace totem::mesh {

class RadioArbiter {
public:
    void setStack(IMeshStack* stack) { stack_ = stack; }
    // Precondition: setStack() was called with a non-null stack.
    IMeshStack& current() { return *stack_; }
    void pump();

private:
    IMeshStack* stack_ = nullptr;
};

}  // namespace totem::mesh
