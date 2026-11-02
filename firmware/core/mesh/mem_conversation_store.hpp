#pragma once

#include "core/mesh/conversation_store.hpp"

namespace totem::mesh {

// In-memory IConversationStore over a plain vector (insertion order). The durable,
// encrypted on-SD store belongs to the security-vault spec, not this one.
class MemConversationStore : public IConversationStore {
public:
    void append(const Message& m) override;
    bool setDelivery(MsgId id, Delivery d) override;
    std::vector<Message> forPeer(const PeerId& peer) const override;
    std::vector<Message> all() const override;

private:
    std::vector<Message> msgs_;
};

}  // namespace totem::mesh
