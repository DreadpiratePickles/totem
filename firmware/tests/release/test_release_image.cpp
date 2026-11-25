// Built only with TOTEM_RELEASE. What a release image must do that a dev image need not.
#include <gtest/gtest.h>

#include <set>

#include "boards/sim/host_entropy.hpp"
#include "boards/sim/sim_board.hpp"
#include "core/mesh/mem_contact_store.hpp"
#include "core/mesh/mem_conversation_store.hpp"
#include "core/mesh/sim_mesh_adapter.hpp"
#include "core/services/mesh_service.hpp"
#include "core/services/security_service.hpp"
#include "fixtures/seeded_entropy.hpp"

#if !defined(TOTEM_RELEASE)
#error "This file belongs to the release build only."
#endif

using namespace totem;

namespace {
struct MeshRig {
    ferrum::Bus bus;
    boards::SimBoard board;
    ServiceContext ctx{bus, board};
    mesh::MemContactStore cs;
    mesh::MemConversationStore ms;
    mesh::SimMeshAdapter adapter{mesh::PeerId{{1, 1, 1, 1, 1, 1}}};
    mesh::RadioArbiter radio;
    boards::HostEntropy trng;
    MeshService svc{fixtures::identity(1), cs, ms, radio};
    MeshRig() { radio.setStack(&adapter); }
    int send() {
        return bus
            .dispatch(ferrum::Command{
                "mesh.send",
                ferrum::Value(ferrum::Value::Map{
                    {"peer", ferrum::Value(ferrum::Value::Bytes{2, 2, 2, 2, 2, 2})},
                    {"body", ferrum::Value(std::string("ridge"))}}),
                ferrum::Tier::T1, 1, ferrum::Source::Local})
            .code;
    }
};
}  // namespace

TEST(ReleaseImage, MeshDoesNotStartWithoutALinkKey) {
    MeshRig r;
    r.svc.start(r.ctx);
    EXPECT_NE(r.send(), MeshService::kSendOk);
    EXPECT_TRUE(r.adapter.takeOutbound().empty());
}

TEST(ReleaseImage, MeshSendsOnlyEncryptedFramesWithFreshNonces) {
    MeshRig r;
    crypto::Key32 key{};
    key.fill(9);
    r.svc.setLinkKey(key, r.trng);
    r.svc.start(r.ctx);
    std::set<std::vector<uint8_t>> nonces;
    for (int i = 0; i < 64; ++i) ASSERT_EQ(r.send(), MeshService::kSendOk);
    const auto out = r.adapter.takeOutbound();
    ASSERT_EQ(out.size(), 64u);
    for (const auto& [to, bytes] : out) {
        ASSERT_GT(bytes.size(), 25u);
        EXPECT_EQ(bytes[0], mesh::kSecureVersion);
        EXPECT_FALSE(mesh::decode(bytes));
        EXPECT_TRUE(nonces.emplace(bytes.begin() + 1, bytes.begin() + 25).second);
    }
}

TEST(ReleaseImage, TheCxxSendAndTickDoNotTransmitPlaintextEither) {
    for (bool start : {false, true}) {
        MeshRig r;
        if (start) r.svc.start(r.ctx);
        r.svc.send(mesh::PeerId{{2, 2, 2, 2, 2, 2}}, "ridge");
        for (uint64_t t = 0; t < 10; ++t) r.svc.tick(t * MeshService::kAckTimeoutMs);
        EXPECT_TRUE(r.adapter.takeOutbound().empty()) << start;
        ASSERT_EQ(r.ms.all().size(), 1u);
        EXPECT_EQ(r.ms.all()[0].delivery, mesh::Delivery::Failed);
    }
}

TEST(ReleaseImage, MeshReceivesOnlySealedFrames) {
    MeshRig r;
    crypto::Key32 key{};
    key.fill(9);
    r.svc.setLinkKey(key, r.trng);
    r.svc.start(r.ctx);
    const mesh::PeerId from{{2, 2, 2, 2, 2, 2}};
    auto hear = [&](const std::vector<uint8_t>& f) {
        r.adapter.injectInbound(from, f);
        r.adapter.poll();
    };
    auto frame = [&](mesh::MsgId id, const char* body) {
        return mesh::Frame{mesh::kCurrentVersion, mesh::FrameType::Text, id, from, r.adapter.self(), 0, body};
    };
    // Version 1: no row, no contact, no answer, text or ack.
    hear(mesh::encode(frame(1, "plain")));
    EXPECT_TRUE(r.ms.all().empty());
    EXPECT_TRUE(r.cs.list().empty());
    ASSERT_EQ(r.send(), MeshService::kSendOk);
    ASSERT_EQ(r.adapter.takeOutbound().size(), 1u);
    mesh::Frame ack = frame(r.ms.all()[0].id, "");
    ack.type = mesh::FrameType::Ack;
    hear(mesh::encode(ack));
    EXPECT_EQ(r.ms.all()[0].delivery, mesh::Delivery::Sent);
    EXPECT_TRUE(r.adapter.takeOutbound().empty());

    // Version 2: stored, and the ack is sealed. A wrong key or a flipped bit is silence.
    crypto::Nonce24 nonce{};
    nonce.fill(3);
    crypto::Key32 wrong = key;
    wrong[0] ^= 1;
    hear(mesh::encodeSecure(frame(7, "forged"), wrong, nonce));
    auto bad = mesh::encodeSecure(frame(7, "forged"), key, nonce);
    bad.back() ^= 1;
    hear(bad);
    EXPECT_TRUE(r.ms.forPeer(from).size() == 1u);  // our own outbound
    EXPECT_TRUE(r.adapter.takeOutbound().empty());
    hear(mesh::encodeSecure(frame(7, "sealed"), key, nonce));
    ASSERT_EQ(r.ms.forPeer(from).size(), 2u);
    EXPECT_EQ(r.ms.forPeer(from)[1].body, "sealed");
    const auto out = r.adapter.takeOutbound();
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].second[0], mesh::kSecureVersion);
    const auto got = mesh::decodeSecure(out[0].second, key);
    ASSERT_TRUE(got);
    EXPECT_EQ(got->type, mesh::FrameType::Ack);
    EXPECT_EQ(got->id, 7u);
}

// What C-2 does not cover. A version 2 frame carries no freshness, so with a peer that is NOT a bound
// contact a recording is deduplicated only by the conversation log: once that is gone (a reboot, or 256
// newer messages) the recording is accepted again. This test pins the limit so a change is noticed.
// Bound contacts are covered by MeshServiceSession.NothingRecordedWorksAfterAPowerCycleWithAnEmptyLog.
TEST(ReleaseImage, KnownLimitAVersion2RecordingIsAcceptedAgainAfterAReboot) {
    crypto::Key32 key{};
    key.fill(9);
    const mesh::PeerId from{{2, 2, 2, 2, 2, 2}};
    crypto::Nonce24 nonce{};
    for (int boot = 0; boot < 2; ++boot) {
        MeshRig r;
        r.svc.setLinkKey(key, r.trng);
        r.svc.start(r.ctx);
        const auto f = mesh::encodeSecure(
            {mesh::kCurrentVersion, mesh::FrameType::Text, 7, from, r.adapter.self(), 0, "recorded"}, key, nonce);
        for (int i = 0; i < 3; ++i) r.adapter.injectInbound(from, f);
        r.adapter.poll();
        EXPECT_EQ(r.ms.all().size(), 1u);  // within one boot, once
        EXPECT_EQ(r.cs.get(from)->trust, mesh::Trust::Unverified);
    }
}

TEST(ReleaseImage, UnprovisionedVaultSealsNothing) {
    ferrum::Bus bus;
    boards::SimBoard board;
    ServiceContext ctx{bus, board};
    boards::HostEntropy trng;
    SecurityService svc{trng, std::nullopt};
    svc.start(ctx);
    const auto res = bus.dispatch(ferrum::Command{
        "security.seal_log",
        ferrum::Value(ferrum::Value::Map{{"data", ferrum::Value(ferrum::Value::Bytes{1})}}),
        ferrum::Tier::T1, 1, ferrum::Source::Local});
    EXPECT_EQ(res.code, SecurityService::kNotProvisioned);
    EXPECT_EQ(svc.logCount(), 0u);
}
