#pragma once

#include <cstddef>

#include "core/mesh/conversation_store.hpp"

namespace totem::mesh {

// In-memory IConversationStore over a plain vector (insertion order). The durable,
// encrypted on-SD store belongs to the security-vault spec, not this one.
//
// Bounded working set: append() keeps at most kMaxMessages, evicting the oldest first. Without this
// cap an unauthenticated inbound-frame flood on the mesh grows the log until the ESP32 runs out of
// RAM (and the per-frame O(n) dedup scan amplifies it to O(n^2) CPU). The cap bounds both.
class MemConversationStore : public IConversationStore {
public:
    static constexpr size_t kMaxMessages = 256;

    void append(const Message& m) override;
    bool setDelivery(MsgId id, Delivery d) override;
    std::vector<Message> forPeer(const PeerId& peer) const override;
    std::vector<Message> all() const override;
    size_t size() const { return msgs_.size(); }

private:
    std::vector<Message> msgs_;
};

}  // namespace totem::mesh
