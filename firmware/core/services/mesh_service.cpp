#include "core/services/mesh_service.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "core/mesh/contact_card.hpp"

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

void MeshService::setLinkKey(const crypto::Key32& key, crypto::IEntropy& entropy) {
    linkKey_ = key;
    entropy_ = &entropy;
}

void MeshService::start(ServiceContext& ctx) {
    // A release image has no plaintext mesh. Dev and host tests may omit the key.
#if defined(TOTEM_RELEASE)
    if (!linkKey_) return;
#endif
    bus_ = &ctx.bus;
    clock_ = &ctx.board.clock();
    haptics_ = &ctx.board.haptics();
    radio_.current().setOnReceive([this](const mesh::MeshPacket& p) { onReceive_(p); });

    // Local-only: sending transmits under the owner's identity.
    bus_->registerHandler("mesh.send", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        if (cmd.source != ferrum::Source::Local) return ferrum::CommandResult{kSendRejected, {}};
        const ferrum::Value* peerV = cmd.args.get("peer");
        const ferrum::Value* bodyV = cmd.args.get("body");
        if (!peerV || !bodyV || !peerV->is<ferrum::Value::Bytes>() || !bodyV->is<std::string>())
            return ferrum::CommandResult{kSendBadArgs, {}};
        const auto& pb = peerV->as<ferrum::Value::Bytes>();
        mesh::PeerId peer{};
        if (pb.size() != peer.size()) return ferrum::CommandResult{kSendBadArgs, {}};
        std::copy(pb.begin(), pb.end(), peer.begin());
        mesh::MsgId id = 0;
        int code = send(peer, bodyV->as<std::string>(), &id);
        if (code != kSendOk) return ferrum::CommandResult{code, {}};
        return ferrum::CommandResult{
            kSendOk, ferrum::Value(ferrum::Value::Map{{"id", ferrum::Value(static_cast<int64_t>(id))}})};
    });

    // T2: explicit user confirmation of an existing, key-bound contact. Dispatch already
    // refuses External-sourced callers for >= T2, so an over-the-air frame can never get here.
    bus_->registerHandler("contact.verify", ferrum::Tier::T2, [this](const ferrum::Command& cmd) {
        const ferrum::Value* peerV = cmd.args.get("peer");
        if (!peerV || !peerV->is<ferrum::Value::Bytes>()) return ferrum::CommandResult{kVerifyBadArgs, {}};
        const auto& pb = peerV->as<ferrum::Value::Bytes>();
        mesh::PeerId peer{};
        if (pb.size() != peer.size()) return ferrum::CommandResult{kVerifyBadArgs, {}};
        std::copy(pb.begin(), pb.end(), peer.begin());
        const mesh::Contact* c = contacts_.get(peer);
        if (!c) return ferrum::CommandResult{kVerifyUnknown, {}};
        // A TOFU contact carries an all-zero placeholder pub: there is no key to vouch for.
        if (c->pub == mesh::PublicKey{}) return ferrum::CommandResult{kVerifyNoKey, {}};
        contacts_.setTrust(peer, mesh::Trust::Verified);
        publishContact_(*contacts_.get(peer));
        return ferrum::CommandResult{kVerifyOk, {}};
    });

    // T3: never invoked by Bus::dispatch in Phase 0 (it answers 202 first). Inert on purpose:
    // if a future confirmation path ever reaches it, it still must not wipe anything until the
    // real reset (key regeneration + store wipe) is implemented behind that confirmation.
    bus_->registerHandler("mesh.identity.reset", ferrum::Tier::T3, [](const ferrum::Command&) {
        return ferrum::CommandResult{kIdentityResetChallenge, {}};
    });
}

void MeshService::publishContact_(const mesh::Contact& c) {
    publish_("mesh.contact", {{"peer", peerValue(c.id)},
                              {"name", ferrum::Value(c.name)},
                              {"trust", ferrum::Value(static_cast<int64_t>(c.trust))}});
}

void MeshService::onNfcCard(const std::vector<uint8_t>& cardBytes) {
    // decodeCard rejects anything malformed AND any card whose embedded id != peerIdOf(pub),
    // so on success the (pub, id) pair is self-consistent and physically presented by the user.
    auto card = mesh::decodeCard(cardBytes);
    if (!card) {
        if (haptics_) haptics_->buzz(kHapticBadCard);
        return;  // no contact change, no event
    }
    // Authoritative bind: overwrite whatever is stored under this id with the card's exact
    // pub/id/name, Verified. A stored contact is never marked Verified while keeping a pub
    // that differs from the card's.
    card->trust = mesh::Trust::Verified;
    contacts_.bind(*card);
    publishContact_(*card);
    if (haptics_) haptics_->buzz(kHapticConfirm);
}

mesh::MsgId MeshService::allocId_() {
    // Monotonic, and never an id already present in the conversation log (a peer-chosen
    // inbound id, or one persisted from before a restart) - Rx drops id collisions.
    auto all = conversations_.all();
    for (;;) {
        mesh::MsgId id = nextId_++;
        bool used = false;
        for (const mesh::Message& m : all) {
            if (m.id == id) {
                used = true;
                break;
            }
        }
        if (!used) return id;
    }
}

void MeshService::setDelivery_(mesh::MsgId id, mesh::Delivery d) {
    if (conversations_.setDelivery(id, d)) {
        publish_("mesh.delivery", {{"id", ferrum::Value(static_cast<int64_t>(id))},
                                   {"delivery", ferrum::Value(static_cast<int64_t>(d))}});
    }
}

int MeshService::send(const mesh::PeerId& peer, const std::string& body, mesh::MsgId* out_id) {
    if (body.size() > mesh::kMaxBody) return kSendBodyTooLong;  // nothing stored, nothing sent

    const uint64_t now = clock_ ? clock_->now_ms() : 0;
    mesh::Message m;
    m.id = allocId_();
    m.peer = peer;
    m.dir = mesh::Dir::Out;
    m.body = body;
    m.ts_ms = now;
    m.delivery = mesh::Delivery::Queued;
    conversations_.append(m);
    publish_("mesh.message", {{"peer", peerValue(m.peer)},
                              {"body", ferrum::Value(m.body)},
                              {"dir", ferrum::Value(static_cast<int64_t>(m.dir))},
                              {"delivery", ferrum::Value(static_cast<int64_t>(m.delivery))}});

    pending_.push_back(Pending{m.id, peer, body, now, 0});
    if (sendFrame_(mesh::FrameType::Text, m.id, peer, body)) setDelivery_(m.id, mesh::Delivery::Sent);
    // else: stays Queued; tick() retries it.
    if (out_id) *out_id = m.id;
    return kSendOk;
}

void MeshService::tick(uint64_t now_ms) {
    // Iterate by index and re-read pending_.size() each pass (no cached size/iterators):
    // entries are erased mid-loop, and setDelivery_ publishes to subscribers which could
    // (in principle) call send() and grow pending_ re-entrantly.
    for (size_t i = 0; i < pending_.size();) {
        Pending& p = pending_[i];
        if (now_ms < p.last_send_ms || now_ms - p.last_send_ms < kAckTimeoutMs) {
            ++i;
            continue;
        }
        if (p.retries >= kMaxRetries) {
            const mesh::MsgId id = p.id;
            pending_.erase(pending_.begin() + static_cast<std::ptrdiff_t>(i));
            setDelivery_(id, mesh::Delivery::Failed);
            continue;  // do not advance: erase shifted the next entry into slot i
        }
        p.retries++;
        p.last_send_ms = now_ms;
        const mesh::MsgId id = p.id;
        const mesh::PeerId peer = p.peer;
        const std::string body = p.body;
        if (sendFrame_(mesh::FrameType::Text, id, peer, body)) {
            // Promotes a message whose first transmit was refused (Queued) to Sent; a no-op
            // for an already-Sent one (setDelivery_ would re-publish, so check first).
            for (const mesh::Message& m : conversations_.all()) {
                if (m.id == id) {
                    if (m.delivery == mesh::Delivery::Queued) setDelivery_(id, mesh::Delivery::Sent);
                    break;
                }
            }
        }
        ++i;
    }
}

void MeshService::publish_(const char* topic, ferrum::Value::Map data) {
    if (bus_) bus_->publish(ferrum::Event{topic, ferrum::Value(std::move(data))});
}

bool MeshService::sendFrame_(mesh::FrameType type, mesh::MsgId id, const mesh::PeerId& to,
                             const std::string& body) {
    mesh::IMeshStack& stack = radio_.current();
    mesh::Frame f{mesh::kCurrentVersion, type, id, stack.self(), to, clock_ ? clock_->now_ms() : 0, body};
    std::vector<uint8_t> bytes;
    if (linkKey_) {
        crypto::Nonce24 nonce{};
        // Fail closed: no entropy, no frame. tick() retries it.
        if (!entropy_->fill(nonce.data(), nonce.size())) return false;
        bytes = mesh::encodeSecure(f, *linkKey_, nonce);
    } else {
        bytes = mesh::encode(f);
    }
    if (bytes.empty()) return false;  // encode() signals an oversize body with an empty vector
    return stack.send(bytes, to);
}

void MeshService::onReceive_(const mesh::MeshPacket& pkt) {
    // Malformed / wrong-version / truncated / bad mac => nullopt => silently ignored.
    std::optional<mesh::Frame> f;
    if (linkKey_ && !pkt.bytes.empty() && pkt.bytes[0] == mesh::kSecureVersion) {
        f = mesh::decodeSecure(pkt.bytes, *linkKey_);
    } else if (!linkKey_) {
        f = mesh::decode(pkt.bytes);
    }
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
        // Acked: no longer pending, so tick() stops retransmitting it.
        for (size_t i = 0; i < pending_.size(); ++i) {
            if (pending_[i].id == f.id) {
                pending_.erase(pending_.begin() + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
        setDelivery_(f.id, mesh::Delivery::Acked);
        return;
    }
}

}  // namespace totem
