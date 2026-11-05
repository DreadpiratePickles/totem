#include "core/mesh/radio_arbiter.hpp"

namespace totem::mesh {

void RadioArbiter::pump() {
    if (stack_) stack_->poll();  // no-op until a stack is attached (safe every loop tick)
}

}  // namespace totem::mesh
