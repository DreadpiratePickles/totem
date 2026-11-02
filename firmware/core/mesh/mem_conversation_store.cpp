#include "core/mesh/mem_conversation_store.hpp"

namespace totem::mesh {

void MemConversationStore::append(const Message& m) {
    msgs_.push_back(m);
}

bool MemConversationStore::setDelivery(MsgId id, Delivery d) {
    for (Message& m : msgs_) {
        if (m.id == id) {
            m.delivery = d;
            return true;
        }
    }
    return false;
}

std::vector<Message> MemConversationStore::forPeer(const PeerId& peer) const {
    std::vector<Message> out;
    for (const Message& m : msgs_) {
        if (m.peer == peer) out.push_back(m);
    }
    return out;
}

std::vector<Message> MemConversationStore::all() const {
    return msgs_;
}

}  // namespace totem::mesh
