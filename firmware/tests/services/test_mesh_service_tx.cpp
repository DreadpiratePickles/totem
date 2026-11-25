#include <gtest/gtest.h>

#include <set>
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

struct TxRig {
    ferrum::Bus bus;
    boards::SimBoard board;
    ServiceContext ctx{bus, board};
    mesh::MemContactStore cs;
    mesh::MemConversationStore ms;
    mesh::SimMeshAdapter adapter{mesh::PeerId{{1, 1, 1, 1, 1, 1}}};
    mesh::RadioArbiter radio;
    MeshService svc;
    mesh::PeerId peer{{2, 2, 2, 2, 2, 2}};
    std::vector<ferrum::Event> events;
    int msgs = 0, deliveries = 0;

    TxRig() : svc(fixtures::identity(1), cs, ms, radio) {
        radio.setStack(&adapter);
        svc.start(ctx);
        for (const char* t : {"mesh.message", "mesh.delivery"})
            bus.subscribe(t, [this](const ferrum::Event& e) {
                events.push_back(e);
                if (e.topic == "mesh.message") msgs++;
                if (e.topic == "mesh.delivery") deliveries++;
            });
    }

    ferrum::CommandResult send(const std::string& body) {
        ferrum::Value::Map args{{"peer", ferrum::Value(ferrum::Value::Bytes(peer.begin(), peer.end()))},
                                {"body", ferrum::Value(body)}};
        return bus.dispatch(ferrum::Command{"mesh.send", ferrum::Value(args), ferrum::Tier::T1, 1,
                                            ferrum::Source::Local});
    }
    void ack(mesh::MsgId id) {
        adapter.injectInbound(
            peer, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Ack, id, peer, adapter.self(), 0, ""}));
        adapter.poll();
    }
};
}  // namespace

TEST(MeshServiceTx, SendTransmitsAndAckAdvancesDelivery) {
    TxRig r;
    auto res = r.send("hi");
    EXPECT_EQ(res.code, MeshService::kSendOk);

    // Exactly one outbound text frame, addressed to the peer, stamped by the service.
    auto out = r.adapter.takeOutbound();
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].first, r.peer);
    auto f = mesh::decode(out[0].second);
    ASSERT_TRUE(f);
    EXPECT_EQ(f->type, mesh::FrameType::Text);
    EXPECT_EQ(f->body, "hi");
    EXPECT_EQ(f->from, r.adapter.self());
    EXPECT_EQ(f->to, r.peer);

    // Stored Out/Sent; mesh.message (Queued) then mesh.delivery (Sent) were published.
    auto stored = r.ms.forPeer(r.peer);
    ASSERT_EQ(stored.size(), 1u);
    EXPECT_EQ(stored[0].dir, mesh::Dir::Out);
    EXPECT_EQ(stored[0].delivery, mesh::Delivery::Sent);
    EXPECT_EQ(stored[0].id, f->id);
    EXPECT_EQ(r.msgs, 1);
    EXPECT_EQ(r.deliveries, 1);
    ASSERT_EQ(r.events.size(), 2u);
    EXPECT_EQ(r.events[0].topic, "mesh.message");
    EXPECT_EQ(r.events[0].data.get("peer")->as<ferrum::Value::Bytes>(),
              ferrum::Value::Bytes(r.peer.begin(), r.peer.end()));
    EXPECT_EQ(r.events[0].data.get("body")->as<std::string>(), "hi");
    EXPECT_EQ(r.events[0].data.get("dir")->as<int64_t>(), static_cast<int64_t>(mesh::Dir::Out));
    EXPECT_EQ(r.events[0].data.get("delivery")->as<int64_t>(), static_cast<int64_t>(mesh::Delivery::Queued));
    EXPECT_EQ(r.events[1].topic, "mesh.delivery");
    EXPECT_EQ(r.events[1].data.get("id")->as<int64_t>(), static_cast<int64_t>(f->id));
    EXPECT_EQ(r.events[1].data.get("delivery")->as<int64_t>(), static_cast<int64_t>(mesh::Delivery::Sent));

    // The peer's ack (from peer, to self) advances it to Acked and publishes once more.
    r.ack(f->id);
    EXPECT_EQ(r.ms.forPeer(r.peer)[0].delivery, mesh::Delivery::Acked);
    EXPECT_EQ(r.deliveries, 2);
    EXPECT_EQ(r.events.back().data.get("delivery")->as<int64_t>(), static_cast<int64_t>(mesh::Delivery::Acked));

    // Acked messages are no longer pending: no retransmit however long we wait.
    r.svc.tick(10 * MeshService::kAckTimeoutMs);
    EXPECT_TRUE(r.adapter.takeOutbound().empty());

    // Ids are unique and monotonic across sends.
    r.send("again");
    auto out2 = r.adapter.takeOutbound();
    ASSERT_EQ(out2.size(), 1u);
    EXPECT_GT(mesh::decode(out2[0].second)->id, f->id);
}

TEST(MeshServiceTx, NoAckRetriesThenFails) {
    TxRig r;
    ASSERT_EQ(r.send("hello").code, MeshService::kSendOk);
    ASSERT_EQ(r.adapter.takeOutbound().size(), 1u);  // initial transmit
    const mesh::MsgId id = r.ms.all()[0].id;
    const uint64_t t0 = r.ms.all()[0].ts_ms;  // the exact send time, not a later clock read
    const int deliveriesAfterSend = r.deliveries;

    // Before the timeout elapses nothing is re-sent.
    r.svc.tick(t0 + MeshService::kAckTimeoutMs - 1);
    EXPECT_TRUE(r.adapter.takeOutbound().empty());

    // Each timeout re-sends the same frame (same id), kMaxRetries times, still Sent.
    uint64_t now = t0;
    for (int i = 1; i <= MeshService::kMaxRetries; ++i) {
        now += MeshService::kAckTimeoutMs;
        r.svc.tick(now);
        auto out = r.adapter.takeOutbound();
        ASSERT_EQ(out.size(), 1u) << "retransmit " << i;
        auto f = mesh::decode(out[0].second);
        ASSERT_TRUE(f);
        EXPECT_EQ(f->id, id);
        EXPECT_EQ(f->body, "hello");
        EXPECT_EQ(r.ms.all()[0].delivery, mesh::Delivery::Sent);
        // A tick before the next timeout does nothing.
        r.svc.tick(now + 1);
        EXPECT_TRUE(r.adapter.takeOutbound().empty());
    }
    EXPECT_EQ(r.deliveries, deliveriesAfterSend);

    // Retries exhausted: the next timeout fails the message (no further transmit).
    now += MeshService::kAckTimeoutMs;
    r.svc.tick(now);
    EXPECT_TRUE(r.adapter.takeOutbound().empty());
    EXPECT_EQ(r.ms.all()[0].delivery, mesh::Delivery::Failed);
    EXPECT_EQ(r.deliveries, deliveriesAfterSend + 1);
    EXPECT_EQ(r.events.back().topic, "mesh.delivery");
    EXPECT_EQ(r.events.back().data.get("delivery")->as<int64_t>(), static_cast<int64_t>(mesh::Delivery::Failed));

    // Dropped from pending: stays Failed, never re-sent, no further events.
    r.svc.tick(now + 100 * MeshService::kAckTimeoutMs);
    EXPECT_TRUE(r.adapter.takeOutbound().empty());
    EXPECT_EQ(r.deliveries, deliveriesAfterSend + 1);
}

TEST(MeshServiceTx, OverLongBodyNotTransmitted) {
    TxRig r;
    auto res = r.send(std::string(200, 'x'));
    EXPECT_NE(res.code, 0);
    EXPECT_EQ(res.code, MeshService::kSendBodyTooLong);
    EXPECT_TRUE(r.adapter.takeOutbound().empty());
    EXPECT_EQ(r.ms.all().size(), 0u);  // nothing stored either
    EXPECT_EQ(r.msgs, 0);
    EXPECT_EQ(r.deliveries, 0);

    // Boundary: exactly kMaxBody is accepted.
    EXPECT_EQ(r.send(std::string(mesh::kMaxBody, 'y')).code, MeshService::kSendOk);
    EXPECT_EQ(r.adapter.takeOutbound().size(), 1u);

    // Malformed args are rejected with a defined code and nothing is sent.
    auto bad = r.bus.dispatch(ferrum::Command{"mesh.send", ferrum::Value(ferrum::Value::Map{{"body", "x"}}),
                                              ferrum::Tier::T1, 1, ferrum::Source::Local});
    EXPECT_EQ(bad.code, MeshService::kSendBadArgs);
    EXPECT_TRUE(r.adapter.takeOutbound().empty());
}

namespace {
// Sends one encrypted frame and returns its 24-byte nonce.
std::vector<uint8_t> nonceOnAir(uint8_t node, totem::crypto::IEntropy& trng) {
    ferrum::Bus bus;
    boards::SimBoard board;
    ServiceContext ctx{bus, board};
    mesh::MemContactStore cs;
    mesh::MemConversationStore ms;
    mesh::SimMeshAdapter adapter{mesh::PeerId{{node, 1, 1, 1, 1, 1}}};
    mesh::RadioArbiter radio;
    radio.setStack(&adapter);
    MeshService svc(fixtures::identity(node), cs, ms, radio);
    crypto::Key32 key{};
    key.fill(9);
    svc.setLinkKey(key, trng);
    svc.start(ctx);
    svc.send(mesh::PeerId{{2, 2, 2, 2, 2, 2}}, "x");
    const auto out = adapter.takeOutbound();
    if (out.size() != 1 || out[0].second.size() < 25) return {};
    return {out[0].second.begin() + 1, out[0].second.begin() + 25};
}
}  // namespace

TEST(MeshServiceTx, NoncesDoNotRepeatAcrossRebootsOrNodesSharingAKey) {
    fixtures::SeededEntropy trng(1);
    std::set<std::vector<uint8_t>> seen;
    for (uint8_t node : {1, 1, 1, 3, 3})  // same first message id, same recipient, same link key
        EXPECT_TRUE(seen.insert(nonceOnAir(node, trng)).second) << int(node);
}

TEST(MeshServiceTx, NoEntropyMeansNothingOnAir) {
    fixtures::FailingEntropy trng;
    EXPECT_TRUE(nonceOnAir(1, trng).empty());
}
