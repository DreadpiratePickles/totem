#include "core/services/mesh_service.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "core/mesh/contact_card.hpp"

namespace totem {

// One retry clock: the handshake and the message it carries step together.
static_assert(mesh::PeerSessions::kRetryMs == MeshService::kAckTimeoutMs);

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

bool MeshService::setLinkKey(const crypto::Key32& key, crypto::IEntropy& entropy) {
    if (crypto::equal32(key, crypto::Key32{})) {
        keyRefused_ = true;
        return false;
    }
    linkKey_ = crypto::noise::Secret(key);
    entropy_ = &entropy;
    sessions_ = std::make_unique<mesh::PeerSessions>(identity_, key, entropy);
    if (!drawnFrom_) drawIds_();  // once: texts numbered from the first draw may still be pending
    return true;
}

// On failure allocId_ tries again; until then texts are numbered but not transmitted.
void MeshService::drawIds_() {
    uint8_t b[8];
    if (!entropy_->fill(b, sizeof b)) return;
    uint64_t v = 0;
    for (uint8_t x : b) v = (v << 8) | x;
    nextId_ = (v >> 2) | (uint64_t{1} << 61);  // positive as int64, above any counted id
    drawnFrom_ = nextId_;
}

bool MeshService::plaintextAllowed_() const {
#if defined(TOTEM_RELEASE)
    return false;
#else
    return !linkKey_ && !keyRefused_;
#endif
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
        // A TOFU contact carries an all-zero placeholder pub: there is no key to vouch for. It is also a
        // low-order point, like the few other keys refused here.
        if (!mesh::usableKey(c->pub)) return ferrum::CommandResult{kVerifyNoKey, {}};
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
    if (!card || !mesh::usableKey(card->pub)) {
        if (haptics_) haptics_->buzz(kHapticBadCard);
        return;  // no contact change, no event
    }
    // Another key already Verified under this id: refuse (see the header).
    if (const mesh::Contact* known = contacts_.get(card->id);
        known && known->trust == mesh::Trust::Verified && known->pub != mesh::PublicKey{} &&
        known->pub != card->pub) {
        if (haptics_) haptics_->buzz(kHapticBadCard);
        return;
    }
    // Authoritative bind: overwrite whatever else is stored under this id with the card's exact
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
    if (linkKey_ && !drawnFrom_) drawIds_();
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

    pending_.push_back(Pending{m.id, peer, body, now, 0, false});
    if (sendFrame_(mesh::FrameType::Text, m.id, peer, body)) markSent_(m.id);
    // else: stays Queued; tick() retries it, or flush_() sends it when a session is ready.
    if (out_id) *out_id = m.id;
    return kSendOk;
}

void MeshService::markSent_(mesh::MsgId id) {
    for (Pending& p : pending_)
        if (p.id == id) p.sent = true;
    // A no-op for a message already past Queued (setDelivery_ would re-publish, so check first).
    for (const mesh::Message& m : conversations_.all()) {
        if (m.id != id || m.dir != mesh::Dir::Out) continue;
        if (m.delivery == mesh::Delivery::Queued) setDelivery_(id, mesh::Delivery::Sent);
        break;
    }
}

bool MeshService::flush_(const mesh::PeerId& peer) {
    // Ids first: markSent_ publishes, and a subscriber may call send().
    std::vector<mesh::MsgId> ids;
    for (const Pending& p : pending_)
        if (p.peer == peer && (!p.sent || p.retries > 0)) ids.push_back(p.id);
    for (mesh::MsgId id : ids) {
        auto it = std::find_if(pending_.begin(), pending_.end(), [&](const Pending& p) { return p.id == id; });
        if (it == pending_.end()) continue;
        // What was spent waiting for the session does not count against the message itself.
        if (!it->sent) it->retries = 0;
        it->last_send_ms = nowMs_();
        const std::string body = it->body;
        if (sendFrame_(mesh::FrameType::Text, id, peer, body)) markSent_(id);
    }
    return !ids.empty();
}

void MeshService::tick(uint64_t now_ms) {
    if (sessions_ && bus_) {
        sessions_->retain([this](const mesh::PublicKey& pub) {
            const mesh::Contact* c = boundPeer_(mesh::peerIdOf(pub));
            return c && c->pub == pub;
        });
        std::erase_if(sessionIds_, [this](const auto& e) { return !boundPeer_(e.first); });
        for (const auto& out : sessions_->tick(now_ms)) radio_.current().send(out.bytes, out.to);
    }
    // Iterate by index and re-read pending_.size() each pass (no cached size/iterators):
    // entries are erased mid-loop, and setDelivery_ publishes to subscribers which could
    // (in principle) call send() and grow pending_ re-entrantly.
    for (size_t i = 0; i < pending_.size();) {
        Pending& p = pending_[i];
        if (now_ms < p.last_send_ms) p.last_send_ms = now_ms;  // the clock was set back
        if (now_ms - p.last_send_ms < kAckTimeoutMs) {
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
        // Promotes a message whose first transmit was refused (Queued) to Sent.
        if (sendFrame_(mesh::FrameType::Text, id, peer, body)) markSent_(id);
        ++i;
    }
}

void MeshService::publish_(const char* topic, ferrum::Value::Map data) {
    if (bus_) bus_->publish(ferrum::Event{topic, ferrum::Value(std::move(data))});
}

bool MeshService::sendFrame_(mesh::FrameType type, mesh::MsgId id, const mesh::PeerId& to,
                             const std::string& body) {
    // An id not drawn at random may be one the peer has stored from an earlier power cycle: it would ack
    // the text and not show it.
    if (type == mesh::FrameType::Text && linkKey_ && (!drawnFrom_ || id < *drawnFrom_)) return false;
    mesh::IMeshStack& stack = radio_.current();
    mesh::Frame f{mesh::kCurrentVersion, type, id, stack.self(), to, clock_ ? clock_->now_ms() : 0, body};
    if (const mesh::Contact* c = boundPeer_(to)) return sendSession_(f, c->pub);
    std::vector<uint8_t> bytes;
    if (linkKey_) {
        crypto::Nonce24 nonce{};
        // Fail closed: no entropy, no frame. tick() retries it.
        if (!entropy_->fill(nonce.data(), nonce.size())) return false;
        bytes = mesh::encodeSecure(f, linkKey_->b, nonce);
    } else if (plaintextAllowed_()) {
        bytes = mesh::encode(f);
    }
    if (bytes.empty()) return false;  // an oversize body, or plaintext that is not allowed
    return stack.send(bytes, to);
}

const mesh::Contact* MeshService::boundPeer_(const mesh::PeerId& id) const {
    if (!linkKey_ || id == identity_.id) return nullptr;
    const mesh::Contact* c = contacts_.get(id);
    if (!c || c->trust != mesh::Trust::Verified || c->pub == mesh::PublicKey{}) return nullptr;
    return mesh::peerIdOf(c->pub) == id ? c : nullptr;
}

bool MeshService::sendSession_(const mesh::Frame& f, const mesh::PublicKey& peerRef) {
    const mesh::PublicKey peer = peerRef;  // the contact store may move under us
    const uint64_t now = nowMs_();
    const std::vector<uint8_t> plain = mesh::encode(f);
    if (plain.empty()) return false;  // oversize body
    const bool text = f.type == mesh::FrameType::Text;
    mesh::IMeshStack& stack = radio_.current();
    const auto bytes = sessions_->seal(peer, plain, text, now);
    const bool sent = bytes && stack.send(*bytes, f.to);
    // An ack never opens a session.
    if (text && sessions_->needsHandshake(peer, now)) {
        const std::vector<uint8_t> hello = sessions_->initiate(peer, now);
        if (!hello.empty()) stack.send(hello, f.to);  // refused: sessions_->tick() sends it again
    }
    return sent;
}

void MeshService::onSessionFrame_(const mesh::MeshPacket& pkt) {
    const mesh::Contact* c = boundPeer_(pkt.from);
    if (!c) {
        sessions_->forget(pkt.from);  // it was bound once, or there is nothing to forget
        return;
    }
    const mesh::PublicKey peer = c->pub;
    auto rx = sessions_->receive(peer, pkt.bytes, nowMs_());
    if (!rx.reply.empty()) radio_.current().send(rx.reply, pkt.from);
    if (rx.payload && !rx.payload->empty()) {
        // pkt.from is the id of the key that authenticated this payload.
        if (const auto f = mesh::decode(*rx.payload)) onFrame_(*f, pkt.from, true);
    }
    if (rx.established && !flush_(pkt.from) && !rx.payload) {
        // We opened it and have nothing left to say: confirm it, or the peer cannot use it.
        if (const auto bytes = sessions_->seal(peer, {}, false, nowMs_())) radio_.current().send(*bytes, pkt.from);
    }
}

void MeshService::onReceive_(const mesh::MeshPacket& pkt) {
    if (linkKey_ && !pkt.bytes.empty() && pkt.bytes[0] == mesh::kSessionVersion) {
        onSessionFrame_(pkt);
        return;
    }
    // No downgrade: a bound contact speaks version 3 only.
    if (boundPeer_(pkt.from)) return;
    // Malformed / wrong-version / truncated / bad mac => nullopt => silently ignored.
    std::optional<mesh::Frame> f;
    if (linkKey_ && !pkt.bytes.empty() && pkt.bytes[0] == mesh::kSecureVersion) {
        f = mesh::decodeSecure(pkt.bytes, linkKey_->b);
    } else if (plaintextAllowed_()) {
        f = mesh::decode(pkt.bytes);
    }
    if (f) onFrame_(*f, pkt.from, false);
}

void MeshService::onFrame_(const mesh::Frame& f, const mesh::PeerId& from, bool session) {
    // Anti-spoof: the frame's claimed sender must be the transport-level sender, and the
    // frame must be addressed to us. Otherwise it cannot create or alter any state.
    if (f.from != from) return;
    if (f.to != radio_.current().self()) return;

    switch (f.type) {
        case mesh::FrameType::Text: onText_(f, session); break;
        case mesh::FrameType::Ack: onAck_(f); break;
    }
}

bool MeshService::seenText_(const mesh::Frame& f, bool session) const {
    if (session) {
        const auto it = sessionIds_.find(f.from);
        if (it != sessionIds_.end() && std::find(it->second.begin(), it->second.end(), f.id) != it->second.end())
            return true;
    }
    const auto all = conversations_.all();
    return std::any_of(all.begin(), all.end(), [&](const mesh::Message& m) {
        return m.dir == mesh::Dir::In && m.id == f.id && m.peer == f.from && m.session == session;
    });
}

void MeshService::onText_(const mesh::Frame& f, bool session) {
    // A retransmit from the same peer (our earlier ack was lost) is re-acked but stored and announced
    // only once. Other people's ids do not matter: every lookup of an outbound message is by direction.
    if (seenText_(f, session)) {
        sendFrame_(mesh::FrameType::Ack, f.id, f.from, "");
        return;
    }
    if (session) {
        auto& ids = sessionIds_[f.from];
        if (ids.size() >= kSessionIdsMax) ids.erase(ids.begin());
        ids.push_back(f.id);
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
    m.session = session;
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
    // No longer pending, so tick() stops retransmitting it, even when the log has dropped the row.
    std::erase_if(pending_, [&](const Pending& p) { return p.id == f.id && p.peer == f.from; });
    for (const mesh::Message& m : conversations_.all()) {
        if (m.id != f.id || m.dir != mesh::Dir::Out || m.peer != f.from) continue;
        if (m.delivery != mesh::Delivery::Acked) setDelivery_(f.id, mesh::Delivery::Acked);
        return;
    }
}

}  // namespace totem
