#pragma once
// MeshService - the mesh/comms bus service (Task 8: RECEIVE path only).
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
//
// Where the sender's public key comes from: the sim wire Frame carries only a PeerId, not a
// public key, so TOFU here creates the contact with an all-zero placeholder `pub`. The real
// key binding happens out of band via tap-to-trust (NFC contact card, Task 10), which is the
// only path that may set `pub` or raise trust. Because no key travels in a frame, a key swap
// cannot be observed on this path; the guard is structural: inbound frames never write to an
// existing contact.
//
// Extension points for Tasks 9/10 (same class): an outbound-pending table (id -> peer,
// retries) next to the stores, a send(peer, body) entry point using sendFrame_(), and
// onNfcCard() using contacts_ / identity_.

#include <cstdint>
#include <string>

#include "core/bus/bus.hpp"
#include "core/hal/hal.hpp"
#include "core/mesh/contact_store.hpp"
#include "core/mesh/conversation_store.hpp"
#include "core/mesh/identity.hpp"
#include "core/mesh/mesh_stack.hpp"
#include "core/mesh/radio_arbiter.hpp"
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

private:
    void onReceive_(const mesh::MeshPacket& pkt);
    void onText_(const mesh::Frame& f);
    void onAck_(const mesh::Frame& f);
    // Encode + transmit a frame on the current stack (always stamps kCurrentVersion).
    bool sendFrame_(mesh::FrameType type, mesh::MsgId id, const mesh::PeerId& to, const std::string& body);
    void publish_(const char* topic, ferrum::Value::Map data);

    mesh::Identity identity_;
    mesh::IContactStore& contacts_;
    mesh::IConversationStore& conversations_;
    mesh::RadioArbiter& radio_;
    ferrum::Bus* bus_ = nullptr;
    hal::IClock* clock_ = nullptr;
};

}  // namespace totem
