#pragma once

// In-memory IMeshStack for host tests and the simulator: a fake channel with no radio.
// send() records into an outbound log; injectInbound() queues a packet that is delivered
// to the onReceive callback on the next poll() (never synchronously on inject).

#include <cstdint>
#include <deque>
#include <functional>
#include <utility>
#include <vector>

#include "core/mesh/mesh_stack.hpp"

namespace totem::mesh {

class SimMeshAdapter : public IMeshStack {
public:
    explicit SimMeshAdapter(const PeerId& self) : self_(self) {}

    const PeerId& self() const override { return self_; }
    bool send(const std::vector<uint8_t>& frame, const PeerId& to) override;
    void setOnReceive(std::function<void(const MeshPacket&)> cb) override;
    void poll() override;

    // Test hooks.
    void injectInbound(const PeerId& from, std::vector<uint8_t> bytes);
    // Drains and returns the transmit log as (destination, frame) in send order.
    std::vector<std::pair<PeerId, std::vector<uint8_t>>> takeOutbound();

private:
    PeerId self_;
    std::function<void(const MeshPacket&)> onReceive_;
    std::vector<std::pair<PeerId, std::vector<uint8_t>>> outbound_;
    std::deque<MeshPacket> inbound_;
};

}  // namespace totem::mesh
