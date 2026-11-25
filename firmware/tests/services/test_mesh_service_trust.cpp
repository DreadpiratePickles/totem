#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/mesh/contact.hpp"
#include "core/mesh/contact_card.hpp"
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

struct Rig {
    ferrum::Bus bus;
    boards::SimBoard board;
    ServiceContext ctx{bus, board};
    mesh::MemContactStore cs;
    mesh::MemConversationStore ms;
    mesh::SimMeshAdapter adapter{mesh::PeerId{{1, 1, 1, 1, 1, 1}}};
    mesh::RadioArbiter radio;
    MeshService svc;
    std::vector<ferrum::Event> contactEvents;

    Rig() : svc(fixtures::identity(1), cs, ms, radio) {
        radio.setStack(&adapter);
        svc.start(ctx);
        bus.subscribe("mesh.contact", [this](const ferrum::Event& e) { contactEvents.push_back(e); });
    }

    // Pre-seed `from` as an Unverified (placeholder-pub) contact via an inbound text, as in the Rx tests.
    void seedViaInbound(const mesh::PeerId& from) {
        adapter.injectInbound(from, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Text, 42, from,
                                                  adapter.self(), 9, "hi"}));
        adapter.poll();
        contactEvents.clear();  // only events caused by the trust ceremony matter below
    }
};

std::vector<uint8_t> bytesOf(const mesh::PeerId& p) { return std::vector<uint8_t>(p.begin(), p.end()); }
}  // namespace

TEST(MeshServiceTrust, NfcCardVerifiesContactAndUpgrades) {
    Rig r;
    const mesh::Identity peer = fixtures::identity(77);
    r.seedViaInbound(peer.id);
    ASSERT_NE(r.cs.get(peer.id), nullptr);
    ASSERT_EQ(r.cs.get(peer.id)->trust, mesh::Trust::Unverified);
    ASSERT_EQ(r.board.lastHapticEffect(), 0);

    r.svc.onNfcCard(mesh::encodeCard(peer.pub, peer.id, "Dalia"));

    const mesh::Contact* c = r.cs.get(peer.id);
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->trust, mesh::Trust::Verified);
    EXPECT_EQ(c->pub, peer.pub);  // the card's key was bound (placeholder replaced)
    EXPECT_EQ(c->name, "Dalia");
    EXPECT_EQ(r.cs.list().size(), 1u);  // upgraded in place, not duplicated

    ASSERT_EQ(r.contactEvents.size(), 1u);
    const auto& e = r.contactEvents[0];
    EXPECT_EQ(e.data.get("peer")->as<ferrum::Value::Bytes>(), bytesOf(peer.id));
    EXPECT_EQ(e.data.get("name")->as<std::string>(), "Dalia");
    EXPECT_EQ(e.data.get("trust")->as<int64_t>(), static_cast<int64_t>(mesh::Trust::Verified));

    EXPECT_EQ(r.board.lastHapticEffect(), MeshService::kHapticConfirm);
}

TEST(MeshServiceTrust, NfcCardForUnknownPeerAddsVerifiedContact) {
    Rig r;
    const mesh::Identity peer = fixtures::identity(78);
    r.svc.onNfcCard(mesh::encodeCard(peer.pub, peer.id, "Omar"));
    const mesh::Contact* c = r.cs.get(peer.id);
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->trust, mesh::Trust::Verified);
    EXPECT_EQ(c->pub, peer.pub);
    EXPECT_EQ(r.contactEvents.size(), 1u);
    EXPECT_EQ(r.board.lastHapticEffect(), MeshService::kHapticConfirm);
}

TEST(MeshServiceTrust, NfcCardBindsCardPubNeverAnotherStoredPub) {
    // A contact stored under this id with a DIFFERENT pub must not end up Verified-with-that-pub.
    Rig r;
    const mesh::Identity peer = fixtures::identity(79);
    mesh::Contact stale;
    stale.id = peer.id;
    stale.pub = fixtures::identity(1234).pub;  // not the card's key
    stale.name = "stale";
    r.cs.add(stale);

    r.svc.onNfcCard(mesh::encodeCard(peer.pub, peer.id, "Real"));

    const mesh::Contact* c = r.cs.get(peer.id);
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->trust, mesh::Trust::Verified);
    EXPECT_EQ(c->pub, peer.pub);  // Verified is attached to the card's exact key only
    EXPECT_EQ(c->name, "Real");
}

TEST(MeshServiceTrust, BadCardDoesNotChangeTrust) {
    Rig r;
    const mesh::Identity peer = fixtures::identity(77);
    r.seedViaInbound(peer.id);

    r.svc.onNfcCard({0xFF, 0xFF});  // garbage

    EXPECT_EQ(r.cs.get(peer.id)->trust, mesh::Trust::Unverified);
    EXPECT_EQ(r.cs.list().size(), 1u);
    EXPECT_TRUE(r.contactEvents.empty());
    EXPECT_EQ(r.board.lastHapticEffect(), MeshService::kHapticBadCard);
    EXPECT_NE(MeshService::kHapticBadCard, MeshService::kHapticConfirm);

    // A well-formed card whose id does not match its key is rejected the same way.
    r.board.haptics().buzz(0);
    const mesh::Identity other = fixtures::identity(5);
    r.svc.onNfcCard(mesh::encodeCard(other.pub, peer.id, "Spoof"));  // id != peerIdOf(pub)
    EXPECT_EQ(r.cs.get(peer.id)->trust, mesh::Trust::Unverified);
    EXPECT_TRUE(r.contactEvents.empty());
    EXPECT_EQ(r.board.lastHapticEffect(), MeshService::kHapticBadCard);
}

TEST(MeshServiceTrust, OverTheAirFrameNeverVerifies) {
    Rig r;
    const mesh::Identity peer = fixtures::identity(77);
    r.seedViaInbound(peer.id);
    // Further traffic from the same peer must not touch trust.
    r.adapter.injectInbound(peer.id, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Text, 43, peer.id,
                                                   r.adapter.self(), 10, "again"}));
    r.adapter.poll();
    EXPECT_EQ(r.cs.get(peer.id)->trust, mesh::Trust::Unverified);
}

TEST(MeshServiceTrust, ContactVerifyCommandUpgradesBoundContact) {
    Rig r;
    const mesh::Identity peer = fixtures::identity(80);
    mesh::Contact c;
    c.id = peer.id;
    c.pub = peer.pub;
    c.name = "Bound";
    r.cs.add(c);

    ferrum::Command cmd{"contact.verify",
                        ferrum::Value(ferrum::Value::Map{{"peer", ferrum::Value(bytesOf(peer.id))}}),
                        ferrum::Tier::T2, 1, ferrum::Source::Local};
    EXPECT_EQ(r.bus.dispatch(cmd).code, 0);
    EXPECT_EQ(r.cs.get(peer.id)->trust, mesh::Trust::Verified);
    ASSERT_EQ(r.contactEvents.size(), 1u);
    EXPECT_EQ(r.contactEvents[0].data.get("trust")->as<int64_t>(), static_cast<int64_t>(mesh::Trust::Verified));

    // External source can never run it (>= T2).
    cmd.source = ferrum::Source::External;
    r.cs.setTrust(peer.id, mesh::Trust::Unverified);
    EXPECT_EQ(r.bus.dispatch(cmd).code, 403);
    EXPECT_EQ(r.cs.get(peer.id)->trust, mesh::Trust::Unverified);
}

TEST(MeshServiceTrust, ContactVerifyRejectsBadArgsUnknownAndKeylessContacts) {
    Rig r;
    auto verify = [&](ferrum::Value args) {
        return r.bus.dispatch({"contact.verify", std::move(args), ferrum::Tier::T2, 1, ferrum::Source::Local}).code;
    };
    EXPECT_EQ(verify(ferrum::Value(ferrum::Value::Map{})), MeshService::kVerifyBadArgs);
    EXPECT_EQ(verify(ferrum::Value(ferrum::Value::Map{{"peer", ferrum::Value(std::vector<uint8_t>{1, 2})}})),
              MeshService::kVerifyBadArgs);
    const mesh::PeerId nobody{{9, 9, 9, 9, 9, 9}};
    EXPECT_EQ(verify(ferrum::Value(ferrum::Value::Map{{"peer", ferrum::Value(bytesOf(nobody))}})),
              MeshService::kVerifyUnknown);

    // A TOFU contact has no bound key (all-zero placeholder): nothing to verify yet.
    const mesh::PeerId from{{2, 2, 2, 2, 2, 2}};
    r.seedViaInbound(from);
    EXPECT_EQ(verify(ferrum::Value(ferrum::Value::Map{{"peer", ferrum::Value(bytesOf(from))}})),
              MeshService::kVerifyNoKey);
    EXPECT_EQ(r.cs.get(from)->trust, mesh::Trust::Unverified);
    EXPECT_TRUE(r.contactEvents.empty());
}

TEST(MeshServiceTrust, IdentityResetIsTier3) {
    Rig r;
    const mesh::Identity before = fixtures::identity(1);
    const mesh::PeerId from{{2, 2, 2, 2, 2, 2}};
    r.seedViaInbound(from);

    ferrum::Command cmd{"mesh.identity.reset", ferrum::Value(ferrum::Value::Map{}), ferrum::Tier::T3, 7,
                        ferrum::Source::External};
    EXPECT_EQ(r.bus.dispatch(cmd).code, 202);  // challenge, NOT executed
    cmd.source = ferrum::Source::Local;
    cmd.tier = ferrum::Tier::T0;  // underclaiming cannot lower the registered tier
    EXPECT_EQ(r.bus.dispatch(cmd).code, 202);

    EXPECT_EQ(r.svc.identity().pub, before.pub);
    EXPECT_EQ(r.svc.identity().id, before.id);
    EXPECT_EQ(r.cs.list().size(), 1u);  // nothing wiped
}

TEST(MeshServiceTrust, AnExternalCallerCannotSendAsTheOwner) {
    Rig r;
    const mesh::PeerId to{{2, 2, 2, 2, 2, 2}};
    const ferrum::Value args(ferrum::Value::Map{{"peer", ferrum::Value(bytesOf(to))}, {"body", ferrum::Value("hi")}});
    EXPECT_EQ(r.bus.dispatch({"mesh.send", args, ferrum::Tier::T1, 1, ferrum::Source::External}).code, 403);
    EXPECT_TRUE(r.ms.all().empty());
    EXPECT_EQ(r.bus.dispatch({"mesh.send", args, ferrum::Tier::T1, 2, ferrum::Source::Local}).code, 0);
}
