#include "core/mesh/sim_mesh_adapter.hpp"

namespace totem::mesh {

bool SimMeshAdapter::send(const std::vector<uint8_t>& frame, const PeerId& to) {
    outbound_.emplace_back(to, frame);
    return true;
}

void SimMeshAdapter::setOnReceive(std::function<void(const MeshPacket&)> cb) {
    onReceive_ = std::move(cb);
}

void SimMeshAdapter::injectInbound(const PeerId& from, std::vector<uint8_t> bytes) {
    inbound_.push_back(MeshPacket{std::move(bytes), from});
}

std::vector<std::pair<PeerId, std::vector<uint8_t>>> SimMeshAdapter::takeOutbound() {
    std::vector<std::pair<PeerId, std::vector<uint8_t>>> out;
    out.swap(outbound_);
    return out;
}

void SimMeshAdapter::poll() {
    // Deliver exactly what is queued now; packets injected by a callback wait for the next poll.
    std::deque<MeshPacket> batch;
    batch.swap(inbound_);
    if (!onReceive_) return;  // no listener: drop (nothing to deliver to)
    for (const auto& p : batch) onReceive_(p);
}

}  // namespace totem::mesh
