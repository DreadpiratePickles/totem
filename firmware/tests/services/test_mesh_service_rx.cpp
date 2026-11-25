#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/mesh/contact.hpp"
#include "core/mesh/mem_contact_store.hpp"
#include "core/mesh/mem_conversation_store.hpp"
#include "core/mesh/radio_arbiter.hpp"
#include "core/mesh/sim_mesh_adapter.hpp"
#include "core/mesh/wire.hpp"
#include "core/services/mesh_service.hpp"
#include "core/services/service.hpp"
#include "fixtures/seeded_entropy.hpp"

namespace {
using namespace totem;

// Shared fixture: a MeshService wired to in-memory stores and a sim radio.
struct Rig {
    ferrum::Bus bus;
    boards::SimBoard board;
    ServiceContext ctx{bus, board};
    mesh::MemContactStore cs;
    mesh::MemConversationStore ms;
    mesh::SimMeshAdapter adapter{mesh::PeerId{{1, 1, 1, 1, 1, 1}}};
    mesh::RadioArbiter radio;
    MeshService svc;
    int msgs = 0, contacts = 0, deliveries = 0;
    std::vector<ferrum::Event> events;

    Rig() : svc(fixtures::identity(1), cs, ms, radio) {
        radio.setStack(&adapter);
        svc.start(ctx);
        for (const char* t : {"mesh.message", "mesh.contact", "mesh.delivery"})
            bus.subscribe(t, [this](const ferrum::Event& e) {
                events.push_back(e);
                if (e.topic == "mesh.message") msgs++;
                if (e.topic == "mesh.contact") contacts++;
                if (e.topic == "mesh.delivery") deliveries++;
            });
    }
};

std::vector<uint8_t> bytesOf(const mesh::PeerId& p) { return std::vector<uint8_t>(p.begin(), p.end()); }
}  // namespace

TEST(MeshServiceRx, InboundTextCreatesContactMessageAndAcks) {
    Rig r;
    EXPECT_STREQ(r.svc.name(), "mesh");
    mesh::PeerId from{{2, 2, 2, 2, 2, 2}};
    r.adapter.injectInbound(
        from, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Text, 42, from, r.adapter.self(), 9, "yo"}));
    r.adapter.poll();
    EXPECT_EQ(r.msgs, 1);
    EXPECT_EQ(r.contacts, 1);
    ASSERT_NE(r.cs.get(from), nullptr);
    EXPECT_EQ(r.cs.get(from)->trust, mesh::Trust::Unverified);

    // Stored In/Acked.
    auto stored = r.ms.forPeer(from);
    ASSERT_EQ(stored.size(), 1u);
    EXPECT_EQ(stored[0].id, 42u);
    EXPECT_EQ(stored[0].dir, mesh::Dir::In);
    EXPECT_EQ(stored[0].delivery, mesh::Delivery::Acked);
    EXPECT_EQ(stored[0].body, "yo");

    // Event payload shapes (Tasks 9-11 rely on these).
    int seenMsg = 0, seenContact = 0;
    for (const auto& e : r.events) {
        if (e.topic == "mesh.message") {
            seenMsg++;
            EXPECT_EQ(e.data.get("peer")->as<ferrum::Value::Bytes>(), bytesOf(from));
            EXPECT_EQ(e.data.get("body")->as<std::string>(), "yo");
            EXPECT_EQ(e.data.get("dir")->as<int64_t>(), static_cast<int64_t>(mesh::Dir::In));
            EXPECT_EQ(e.data.get("delivery")->as<int64_t>(), static_cast<int64_t>(mesh::Delivery::Acked));
        } else if (e.topic == "mesh.contact") {
            seenContact++;
            EXPECT_EQ(e.data.get("peer")->as<ferrum::Value::Bytes>(), bytesOf(from));
            EXPECT_TRUE(e.data.get("name")->is<std::string>());
            EXPECT_EQ(e.data.get("trust")->as<int64_t>(), static_cast<int64_t>(mesh::Trust::Unverified));
        }
    }
    EXPECT_EQ(seenMsg, 1);
    EXPECT_EQ(seenContact, 1);

    auto out = r.adapter.takeOutbound();  // an ack was sent
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].first, from);
    auto ack = mesh::decode(out[0].second);
    ASSERT_TRUE(ack);
    EXPECT_EQ(ack->type, mesh::FrameType::Ack);
    EXPECT_EQ(ack->id, 42u);
    EXPECT_EQ(ack->version, mesh::kCurrentVersion);
    EXPECT_EQ(ack->to, from);
    EXPECT_EQ(ack->from, r.adapter.self());
}

TEST(MeshServiceRx, MalformedAndStrayAckIgnoredNoAckLoop) {
    Rig r;
    mesh::PeerId from{{2, 2, 2, 2, 2, 2}};
    // (1) garbage bytes: no events, nothing sent, no throw.
    r.adapter.injectInbound(from, {0xFF, 0xFF, 0xFF});
    EXPECT_NO_THROW(r.adapter.poll());
    EXPECT_EQ(r.msgs, 0);
    EXPECT_EQ(r.contacts, 0);
    EXPECT_EQ(r.deliveries, 0);
    EXPECT_TRUE(r.adapter.takeOutbound().empty());
    EXPECT_EQ(r.cs.get(from), nullptr);

    // (2) ack for an unknown id: ignored, and acks are never acked.
    r.adapter.injectInbound(
        from, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Ack, 777, from, r.adapter.self(), 0, ""}));
    r.adapter.poll();
    EXPECT_TRUE(r.adapter.takeOutbound().empty());
    EXPECT_EQ(r.deliveries, 0);
    EXPECT_EQ(r.contacts, 0);
    EXPECT_EQ(r.cs.get(from), nullptr);  // a stray ack must not even create a contact

    // (3) a valid ack for a known outbound message: delivery event, still no reply.
    mesh::Message m;
    m.id = 5; m.peer = from; m.dir = mesh::Dir::Out; m.body = "hi"; m.delivery = mesh::Delivery::Sent;
    r.ms.append(m);
    r.adapter.injectInbound(
        from, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Ack, 5, from, r.adapter.self(), 0, ""}));
    r.adapter.poll();
    EXPECT_EQ(r.deliveries, 1);
    EXPECT_EQ(r.ms.forPeer(from)[0].delivery, mesh::Delivery::Acked);
    EXPECT_TRUE(r.adapter.takeOutbound().empty());
    for (const auto& e : r.events) {
        if (e.topic != "mesh.delivery") continue;
        EXPECT_EQ(e.data.get("id")->as<int64_t>(), 5);
        EXPECT_EQ(e.data.get("delivery")->as<int64_t>(), static_cast<int64_t>(mesh::Delivery::Acked));
    }

    // (4) an ack from a DIFFERENT peer for someone else's message must not alter state.
    mesh::PeerId other{{3, 3, 3, 3, 3, 3}};
    mesh::Message m2 = m;
    m2.id = 6;
    m2.delivery = mesh::Delivery::Sent;
    r.ms.append(m2);
    r.adapter.injectInbound(
        other, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Ack, 6, other, r.adapter.self(), 0, ""}));
    r.adapter.poll();
    EXPECT_EQ(r.deliveries, 1);
    EXPECT_EQ(r.ms.all()[1].delivery, mesh::Delivery::Sent);
    EXPECT_TRUE(r.adapter.takeOutbound().empty());
}

TEST(MeshServiceRx, TofuNeverRaisesTrustOrOverwritesExistingContact) {
    Rig r;
    mesh::PeerId from{{2, 2, 2, 2, 2, 2}};
    mesh::Contact known;
    known.id = from; known.pub.fill(0xAB); known.name = "Ada"; known.trust = mesh::Trust::Verified;
    r.cs.add(known);
    r.adapter.injectInbound(
        from, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Text, 1, from, r.adapter.self(), 0, "hi"}));
    r.adapter.poll();
    ASSERT_NE(r.cs.get(from), nullptr);
    EXPECT_EQ(r.cs.get(from)->trust, mesh::Trust::Verified);
    EXPECT_EQ(r.cs.get(from)->pub, known.pub);
    EXPECT_EQ(r.cs.get(from)->name, "Ada");
    EXPECT_EQ(r.contacts, 0);  // not a new contact
    EXPECT_EQ(r.msgs, 1);

    // An existing Unverified contact is not promoted either.
    mesh::Contact unv;
    unv.id = mesh::PeerId{{4, 4, 4, 4, 4, 4}}; unv.pub.fill(0xCD); unv.name = "Bo";
    r.cs.add(unv);
    r.adapter.injectInbound(
        unv.id, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Text, 2, unv.id, r.adapter.self(), 0, "a"}));
    r.adapter.poll();
    EXPECT_EQ(r.cs.get(unv.id)->trust, mesh::Trust::Unverified);
    EXPECT_EQ(r.cs.get(unv.id)->pub, unv.pub);
    EXPECT_EQ(r.contacts, 0);
}

TEST(MeshServiceRx, SpoofedOrMisaddressedFramesDroppedAndDuplicatesReAckedOnce) {
    Rig r;
    mesh::PeerId from{{2, 2, 2, 2, 2, 2}}, liar{{9, 9, 9, 9, 9, 9}}, notMe{{7, 7, 7, 7, 7, 7}};
    // Transport says `from`, frame claims `liar`: dropped, no state.
    r.adapter.injectInbound(
        from, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Text, 1, liar, r.adapter.self(), 0, "x"}));
    // Addressed to someone else: dropped.
    r.adapter.injectInbound(
        from, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Text, 2, from, notMe, 0, "x"}));
    r.adapter.poll();
    EXPECT_EQ(r.msgs, 0);
    EXPECT_EQ(r.cs.list().size(), 0u);
    EXPECT_TRUE(r.adapter.takeOutbound().empty());

    // Duplicate (retransmit after a lost ack): stored once, re-acked, no second event.
    auto bytes = mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Text, 3, from, r.adapter.self(), 0, "dup"});
    r.adapter.injectInbound(from, bytes);
    r.adapter.injectInbound(from, bytes);
    r.adapter.poll();
    EXPECT_EQ(r.msgs, 1);
    EXPECT_EQ(r.ms.all().size(), 1u);
    EXPECT_EQ(r.adapter.takeOutbound().size(), 2u);
}

TEST(MeshServiceRx, ReceivedFrameNeverRunsPrivilegedCommand) {
    // Invariant: a received frame only ever produces data (store rows) and events.
    // MeshService never calls bus.dispatch(), so a frame cannot reach a Tier>=T2 handler.
    // Prove it by registering a privileged handler and feeding a body that names it.
    Rig r;
    int privilegedRuns = 0;
    r.bus.registerHandler("system.wipe", ferrum::Tier::T2, [&](const ferrum::Command&) {
        privilegedRuns++;
        return ferrum::CommandResult{0, {}};
    });
    mesh::PeerId from{{2, 2, 2, 2, 2, 2}};
    r.adapter.injectInbound(
        from, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Text, 1, from, r.adapter.self(), 0, "system.wipe"}));
    r.adapter.poll();
    EXPECT_EQ(privilegedRuns, 0);
    // The only effects: one contact, one message, one ack.
    EXPECT_EQ(r.cs.list().size(), 1u);
    EXPECT_EQ(r.ms.all().size(), 1u);
    EXPECT_EQ(r.adapter.takeOutbound().size(), 1u);
}
