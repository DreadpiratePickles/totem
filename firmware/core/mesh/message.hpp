#pragma once

// totem::mesh message model - one chat message, plus its direction and delivery state.

#include <cstdint>
#include <string>

#include "core/mesh/identity.hpp"

namespace totem::mesh {

enum class Dir { In, Out };

// Queued: stored, not yet transmitted. Sent: transmitted. Acked: peer confirmed receipt.
// Failed: gave up (e.g. retries exhausted).
enum class Delivery { Queued, Sent, Acked, Failed };

using MsgId = uint64_t;

struct Message {
    MsgId id = 0;
    PeerId peer{};  // the remote party: recipient for Out, sender for In
    Dir dir = Dir::Out;
    std::string body;
    uint64_t ts_ms = 0;
    Delivery delivery = Delivery::Queued;
    bool session = false;  // In: authenticated as from `peer` itself, not just by a link-key holder
};

}  // namespace totem::mesh
