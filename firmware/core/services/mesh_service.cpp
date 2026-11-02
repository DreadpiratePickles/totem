#include "core/services/mesh_service.hpp"

#include <string>
#include <utility>
#include <vector>

namespace totem {

namespace {

ferrum::Value peerValue(const mesh::PeerId& p) {
    return ferrum::Value(ferrum::Value::Bytes(p.begin(), p.end()));
}

// Placeholder display name for a contact first seen over the air: "node-" + lowercase hex
// of the PeerId. The user renames it when they tap-to-trust.
std::string placeholderName(const mesh::PeerId& p) {
    static const char* hex = "0123456789abcdef";
    std::string s = "node-";
    for (uint8_t b : p) {
        s += hex[b >> 4];
        s += hex[b & 0x0F];
    }
    return s;
}

}  // namespace

MeshService::MeshService(mesh::Identity self, mesh::IContactStore& contacts,
                         mesh::IConversationStore& conversations, mesh::RadioArbiter& radio)
    : identity_(std::move(self)), contacts_(contacts), conversations_(conversations), radio_(radio) {}

void MeshService::start(ServiceContext& ctx) {
    bus_ = &ctx.bus;
    clock_ = &ctx.board.clock();
    radio_.current().setOnReceive([this](const mesh::MeshPacket& p) { onReceive_(p); });
}

void MeshService::publish_(const char* topic, ferrum::Value::Map data) {
    if (bus_) bus_->publish(ferrum::Event{topic, ferrum::Value(std::move(data))});
}

bool MeshService::sendFrame_(mesh::FrameType type, mesh::MsgId id, const mesh::PeerId& to,
                             const std::string& body) {
    mesh::IMeshStack& stack = radio_.current();
    mesh::Frame f{mesh::kCurrentVersion, type, id, stack.self(), to, clock_ ? clock_->now_ms() : 0, body};
    std::vector<uint8_t> bytes = mesh::encode(f);
    if (bytes.empty()) return false;  // encode() signals an oversize body with an empty vector
    return stack.send(bytes, to);
}

void MeshService::onReceive_(const mesh::MeshPacket& pkt) {
    // Malformed / wrong-version / truncated => nullopt => silently ignored.
    auto f = mesh::decode(pkt.bytes);
    if (!f) return;
    // Anti-spoof: the frame's claimed sender must be the transport-level sender, and the
    // frame must be addressed to us. Otherwise it cannot create or alter any state.
    if (f->from != pkt.from) return;
    if (f->to != radio_.current().self()) return;

    switch (f->type) {
        case mesh::FrameType::Text: onText_(*f); break;
        case mesh::FrameType::Ack: onAck_(*f); break;
    }
}

void MeshService::onText_(const mesh::Frame& f) {
    // Duplicate / id-collision handling. A retransmit from the same peer (our earlier ack was
    // lost) is re-acked but stored and announced only once. A frame reusing an id that belongs
    // to any OTHER message is dropped, so a peer can never alias our outbound ids.
    for (const mesh::Message& m : conversations_.all()) {
        if (m.id != f.id) continue;
        if (m.dir == mesh::Dir::In && m.peer == f.from) {
            sendFrame_(mesh::FrameType::Ack, f.id, f.from, "");
        }
        return;
    }

    // TOFU: unseen sender -> Unverified contact with a placeholder (all-zero) pub; see header.
    // An existing contact is never touched, so inbound traffic cannot raise trust or rewrite
    // the stored pub/name.
    if (!contacts_.get(f.from)) {
        mesh::Contact c;
        c.id = f.from;
        c.name = placeholderName(f.from);
        c.trust = mesh::Trust::Unverified;
        contacts_.add(c);
        publish_("mesh.contact", {{"peer", peerValue(c.id)},
                                  {"name", ferrum::Value(c.name)},
                                  {"trust", ferrum::Value(static_cast<int64_t>(c.trust))}});
    }

    mesh::Message m;
    m.id = f.id;
    m.peer = f.from;
    m.dir = mesh::Dir::In;
    m.body = f.body;
    m.ts_ms = clock_ ? clock_->now_ms() : 0;
    m.delivery = mesh::Delivery::Acked;  // an inbound message is "received" by definition
    conversations_.append(m);
    publish_("mesh.message", {{"peer", peerValue(m.peer)},
                              {"body", ferrum::Value(m.body)},
                              {"dir", ferrum::Value(static_cast<int64_t>(m.dir))},
                              {"delivery", ferrum::Value(static_cast<int64_t>(m.delivery))}});

    sendFrame_(mesh::FrameType::Ack, f.id, f.from, "");
}

void MeshService::onAck_(const mesh::Frame& f) {
    // Acks are terminal: never answered, never create contacts. Only an ack from the very
    // peer we sent an outbound message to, for a not-yet-acked message, changes state.
    for (const mesh::Message& m : conversations_.all()) {
        if (m.id != f.id) continue;
        if (m.dir != mesh::Dir::Out || m.peer != f.from) return;
        if (m.delivery == mesh::Delivery::Acked) return;
        if (conversations_.setDelivery(f.id, mesh::Delivery::Acked)) {
            publish_("mesh.delivery", {{"id", ferrum::Value(static_cast<int64_t>(f.id))},
                                       {"delivery", ferrum::Value(static_cast<int64_t>(mesh::Delivery::Acked))}});
        }
        return;
    }
}

}  // namespace totem
