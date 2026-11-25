#pragma once
// MeshService - the mesh/comms bus service (Task 8: receive path; Task 9: send path + delivery).
//
// Owns no storage and no radio: contacts, conversations and the active IMeshStack are
// injected by reference (the caller / simulator owns them). Talks to the rest of the OS
// only through ferrum::Bus events - never by calling another service.
//
// ---------------------------------------------------------------------------------------
// Bus event payloads (ferrum::Value::Map). Tasks 9-11 reuse these EXACT shapes.
//
//   Peer representation: "peer" is ALWAYS a ferrum::Value::Bytes (std::vector<uint8_t>) of
//   exactly 6 bytes (a mesh::PeerId). Read it with v.get("peer")->as<ferrum::Value::Bytes>().
//   All integer fields are int64_t (the underlying value of the C++ enum, see below).
//
//   "mesh.message"  one chat message was stored.
//       { "peer":     Bytes[6]   remote party (sender for In, recipient for Out)
//         "body":     string
//         "dir":      int64      mesh::Dir      (0 = In, 1 = Out)
//         "delivery": int64      mesh::Delivery (0 = Queued, 1 = Sent, 2 = Acked, 3 = Failed) }
//       Inbound messages are published as dir = 0 (In), delivery = 2 (Acked).
//
//   "mesh.contact"  a contact was created or changed.
//       { "peer":  Bytes[6]
//         "name":  string
//         "trust": int64         mesh::Trust (0 = Unverified, 1 = Verified) }
//       Receive path publishes this only when a NEW contact is first seen (always trust 0).
//       Task 10 also publishes it (trust 1) when a tapped card or contact.verify verifies a contact.
//
//   "mesh.delivery" an outbound message's delivery state changed.
//       { "id":       int64      mesh::MsgId (uint64 cast to int64)
//         "delivery": int64      mesh::Delivery }
// ---------------------------------------------------------------------------------------
//
// Security invariants of the receive path:
//   * A received frame only ever produces data (store rows) and events. This class never
//     calls Bus::dispatch(), so no frame can reach a Tier>=T2 command handler.
//   * An inbound frame can never raise an existing contact's trust, nor change its stored
//     public key or name. Existing contacts are not touched at all.
//   * Acks are never acked (no ack loop). Ack frames never create contacts.
//   * Frames whose claimed sender differs from the transport-level sender, or that are not
//     addressed to this node, are dropped.
//   * Message ids are the sender's: a text is a duplicate only of one from the same sender, and a text from
//     a session only of another from that peer's sessions. An UNBOUND sender is only a claim: any link-key
//     holder can speak as one and use up its ids, so that its own text is acked and not shown. Nothing received touches an outbound message
//     except an ack from its recipient.
//
// Per-peer sessions (C-2). Only with a link key set.
//   A contact is BOUND when it is Verified, has a real public key, and its id is peerIdOf(that key);
//   only tap-to-trust or contact.verify produce that. Traffic with a bound contact uses version 3
//   frames (core/mesh/session.hpp) and nothing else, in either direction:
//   * A version 1 or 2 frame claiming to be from a bound contact is refused, whether or not a session
//     exists yet. Sessions are RAM only, so "refuse only while a session exists" would let any link-key
//     holder speak as that contact after every reboot or expiry.
//   * Nothing is ever sent to a bound contact under the shared key. Binding is therefore mutual: if only
//     one side has tapped, its messages to the other end as Failed.
//   * A version 3 frame from a peer that is not bound is dropped unread. It creates no contact, no
//     session and no reply.
//   * The text inside a session must name that session's peer as sender and this node as recipient.
//   A message to a bound contact stays Queued until the handshake completes; it is then transmitted and
//   gets the usual kMaxRetries. The handshake has its own bound (PeerSessions::kMaxSends).
//   The stack's self() must be this identity's id, or no session can authenticate.
//   Every other peer keeps using version 2. Un-verifying a contact wipes its session.
//
// Where the sender's public key comes from: the sim wire Frame carries only a PeerId, not a
// public key, so TOFU here creates the contact with an all-zero placeholder `pub`. The real
// key binding happens out of band via tap-to-trust (NFC contact card, Task 10), which is the
// only path that may set `pub` or raise trust. Because no key travels in a frame, a key swap
// cannot be observed on this path; the guard is structural: inbound frames never write to an
// existing contact.
//
// ---------------------------------------------------------------------------------------
// Send path + delivery state machine (Task 9)
//
//   Command "mesh.send" (Tier::T1), args Value::Map:
//       { "peer": Bytes[6]  (same representation as the events above),
//         "body": string    (<= mesh::kMaxBody bytes) }
//   Result codes (CommandResult.code):
//       kSendOk          =   0  accepted; result data = Map{"id": int64 MsgId}
//       kSendBadArgs     = 400  args not a Map / peer not Bytes[6] / body not a string; nothing stored/sent
//       kSendRejected    = 403  not a Local caller; nothing stored/sent
//       kSendBodyTooLong = 413  body > mesh::kMaxBody; nothing stored/sent
//   Note: kSendOk means ACCEPTED. If the radio refuses the frame the message stays Queued and
//   is retried by tick() like any unacked message (a refused attempt consumes a retry).
//
//   State machine per outbound message:
//       Queued --transmit--> Sent --ack--> Acked
//                              |--(no ack for kAckTimeoutMs)--> re-send, up to kMaxRetries times
//                              `--(still no ack kAckTimeoutMs after the last re-send)--> Failed
//   Publishes mesh.message (Queued) at append, mesh.delivery on every later state change.
//   Time is injected: tick(now_ms) is the only retransmit clock; nothing sleeps.
//
// Tap-to-trust + identity reset (Task 10)
//
//   onNfcCard(bytes): the ONLY non-command way a contact becomes Verified. decodeCard() already
//   guarantees id == peerIdOf(pub), so the card is authoritative: the stored contact is
//   overwritten (store.bind) with the card's exact pub/id/name and Verified - a Verified flag is
//   never attached to a pub other than the one on the tapped card. Emits mesh.contact and buzzes
//   kHapticConfirm. A card that fails to decode changes nothing, emits nothing, and buzzes
//   kHapticBadCard. So does a card whose key is a low-order point, and one whose id is already Verified
//   with another key (ids are 48 bits, so a second key for one can be searched for): a tap never moves a
//   Verified contact, or the messages queued for it, to a new key. An id follows from its key, so a
//   legitimate new key is a new contact. Whoever is tapped first keeps the id: there is no removal yet.
//
//   Command "contact.verify" (Tier::T2), args { "peer": Bytes[6] } - explicit user confirmation
//   of an existing contact that already has a bound key. Result codes:
//       kVerifyOk = 0, kVerifyBadArgs = 400, kVerifyUnknown = 404,
//       kVerifyNoKey = 409 (contact still has the all-zero TOFU placeholder pub, or another low-order
//       point: there is no key to verify; tap its card instead). Emits mesh.contact on success.
//
//   Command "mesh.identity.reset" (Tier::T3): dispatch never runs a T3 handler in Phase 0 (it
//   answers 202). The handler is registered so the action exists/is tiered, and is itself inert.
// ---------------------------------------------------------------------------------------

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/bus/bus.hpp"
#include "core/hal/hal.hpp"
#include "core/mesh/contact_store.hpp"
#include "core/mesh/conversation_store.hpp"
#include "core/crypto/entropy.hpp"
#include "core/crypto/primitives.hpp"
#include "core/mesh/identity.hpp"
#include "core/mesh/mesh_stack.hpp"
#include "core/mesh/radio_arbiter.hpp"
#include "core/mesh/session.hpp"
#include "core/mesh/wire.hpp"
#include "core/services/service.hpp"

namespace totem {

class MeshService final : public Service {
public:
    // Stores/arbiter are held by reference and must outlive the service.
    MeshService(mesh::Identity self, mesh::IContactStore& contacts, mesh::IConversationStore& conversations,
                mesh::RadioArbiter& radio);

    const char* name() override { return "mesh"; }
    // Stores the bus + clock and installs the receive handler on the arbiter's CURRENT stack.
    // Precondition: radio.setStack() was already called with a non-null stack.
    void start(ServiceContext& ctx) override;

    // --- send path (Task 9) ---
    // mesh.send result codes (see the block comment above).
    static constexpr int kSendOk = 0;
    static constexpr int kSendBadArgs = 400;
    static constexpr int kSendRejected = 403;
    static constexpr int kSendBodyTooLong = 413;
    // An outbound message with no ack after this long is re-sent (and finally failed).
    static constexpr uint64_t kAckTimeoutMs = 5000;
    // Re-sends after the initial transmit; the message fails kAckTimeoutMs after the last one.
    static constexpr int kMaxRetries = 3;

    // Queue + transmit a text message. Returns a kSend* code; on kSendOk *out_id (if given)
    // receives the allocated MsgId. Same logic the mesh.send handler runs.
    int send(const mesh::PeerId& peer, const std::string& body, mesh::MsgId* out_id = nullptr);
    // Drive retransmits / failures from the injected clock. Call periodically.
    void tick(uint64_t now_ms);

    // --- tap-to-trust + identity reset (Task 10) ---
    // Haptic effect ids passed to board.haptics().buzz(). Distinct, and non-zero (0 = none).
    static constexpr uint8_t kHapticConfirm = 1;  // card accepted, contact Verified
    static constexpr uint8_t kHapticBadCard = 2;  // card rejected, nothing changed
    // contact.verify result codes.
    static constexpr int kVerifyOk = 0;
    static constexpr int kVerifyBadArgs = 400;
    static constexpr int kVerifyUnknown = 404;
    static constexpr int kVerifyNoKey = 409;
    // mesh.identity.reset: the handler never wipes anything in Phase 0; it answers "challenge".
    static constexpr int kIdentityResetChallenge = 202;

    // Handle a tapped NFC contact card (NDEF message bytes). See the block comment above.
    void onNfcCard(const std::vector<uint8_t>& cardBytes);
    // This node's identity (read-only; reset is Tier-3 and inert in Phase 0).
    const mesh::Identity& identity() const { return identity_; }

    // 32-byte mesh link key. When set, every frame on the air is version 2 (XChaCha20-Poly1305 with a
    // random nonce) or, with bound contacts, version 3 (a session with this key as its PSK). `entropy`
    // must outlive the service. Message ids then start at a random value, so a reboot or a second sender
    // cannot reuse one a peer has already stored. Without entropy a text is accepted, never transmitted,
    // and ends as Failed.
    // False for an all-zero key: nothing changes, and a service left without a key then sends nothing.
    // A release build refuses to start without a key and neither sends nor reads plaintext.
    bool setLinkKey(const crypto::Key32& key, crypto::IEntropy& entropy);
    bool hasLinkKey() const { return linkKey_.has_value(); }
    // Ids of session texts remembered for the peer. For tests and diagnostics.
    static constexpr size_t kSessionIdsMax = 64;  // per bound contact
    size_t rememberedTexts(const mesh::PeerId& peer) const {
        const auto it = sessionIds_.find(peer);
        return it == sessionIds_.end() ? 0 : it->second.size();
    }

private:
    struct Pending {
        mesh::MsgId id;
        mesh::PeerId peer;
        std::string body;
        uint64_t last_send_ms;
        int retries;  // re-sends performed so far (0 = only the initial transmit)
        bool sent;    // the radio has accepted it at least once
    };
    mesh::MsgId allocId_();
    void drawIds_();
    void setDelivery_(mesh::MsgId id, mesh::Delivery d);

    void onReceive_(const mesh::MeshPacket& pkt);
    void onText_(const mesh::Frame& f, bool session);
    void onAck_(const mesh::Frame& f);
    // Encode + transmit a frame on the current stack (always stamps kCurrentVersion).
    bool sendFrame_(mesh::FrameType type, mesh::MsgId id, const mesh::PeerId& to, const std::string& body);
    // The contact when it is bound (see above), else nullptr. Invalidated like IContactStore::get().
    const mesh::Contact* boundPeer_(const mesh::PeerId& id) const;
    // Dev and host builds without a key only.
    bool plaintextAllowed_() const;
    bool sendSession_(const mesh::Frame& f, const mesh::PublicKey& peer);
    void onSessionFrame_(const mesh::MeshPacket& pkt);
    void onFrame_(const mesh::Frame& f, const mesh::PeerId& from, bool session);
    // True when this text was stored before. Session texts are remembered apart from the log, which any
    // link-key holder can push rows out of.
    bool seenText_(const mesh::Frame& f, bool session) const;
    // Transmits what was waiting for a session with the peer. False when nothing was.
    bool flush_(const mesh::PeerId& peer);
    void markSent_(mesh::MsgId id);
    uint64_t nowMs_() const { return clock_ ? clock_->now_ms() : 0; }
    void publish_(const char* topic, ferrum::Value::Map data);
    void publishContact_(const mesh::Contact& c);

    mesh::Identity identity_;
    mesh::IContactStore& contacts_;
    mesh::IConversationStore& conversations_;
    mesh::RadioArbiter& radio_;
    ferrum::Bus* bus_ = nullptr;
    hal::IClock* clock_ = nullptr;
    hal::IHaptics* haptics_ = nullptr;
    mesh::MsgId nextId_ = 1;
    std::optional<mesh::MsgId> drawnFrom_;  // ids below it were numbered without entropy, or without a key
    crypto::IEntropy* entropy_ = nullptr;  // set together with linkKey_
    std::optional<crypto::noise::Secret> linkKey_;
    bool keyRefused_ = false;  // someone meant to encrypt: no plaintext, even in a dev build
    std::unique_ptr<mesh::PeerSessions> sessions_;  // set together with linkKey_
    std::map<mesh::PeerId, std::vector<mesh::MsgId>> sessionIds_;  // received, oldest first
    std::vector<Pending> pending_;  // outbound messages awaiting an ack, in send order
};

}  // namespace totem
