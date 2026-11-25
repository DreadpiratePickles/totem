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
