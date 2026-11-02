#pragma once

// totem::mesh transport seam. MeshService talks only to IMeshStack; SimMeshAdapter
// (host tests / simulator) and the future hardware MeshCoreAdapter both implement it.
// Deliberately minimal and transport-agnostic: opaque byte frames addressed by PeerId.

#include <cstdint>
#include <functional>
#include <vector>

#include "core/mesh/identity.hpp"

namespace totem::mesh {

struct MeshPacket {
    std::vector<uint8_t> bytes;
    PeerId from{};
};

struct IMeshStack {
    virtual const PeerId& self() const = 0;
    // Returns true when the stack accepted the frame for transmission.
    virtual bool send(const std::vector<uint8_t>& frame, const PeerId& to) = 0;
    virtual void setOnReceive(std::function<void(const MeshPacket&)> cb) = 0;
    // Drive the stack: deliver any pending inbound packets via the onReceive callback.
    virtual void poll() = 0;
    virtual ~IMeshStack() = default;
};

}  // namespace totem::mesh
