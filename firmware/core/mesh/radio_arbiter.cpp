#include "core/mesh/radio_arbiter.hpp"

namespace totem::mesh {

void RadioArbiter::pump() {
    current().poll();
}

}  // namespace totem::mesh
