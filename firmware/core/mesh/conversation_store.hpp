#pragma once

#include <vector>

#include "core/mesh/message.hpp"

namespace totem::mesh {

// Conversation persistence boundary. Messages are kept in insertion order.
struct IConversationStore {
    virtual void append(const Message& m) = 0;
    // Update the delivery state of the OUTBOUND message with this id. false if no such message. Inbound
    // ids are chosen by other people and may coincide with ours.
    virtual bool setDelivery(MsgId id, Delivery d) = 0;
    // Messages exchanged with `peer`, in insertion order.
    virtual std::vector<Message> forPeer(const PeerId& peer) const = 0;
    // Every message, in insertion order.
    virtual std::vector<Message> all() const = 0;
    virtual ~IConversationStore() = default;
};

}  // namespace totem::mesh
