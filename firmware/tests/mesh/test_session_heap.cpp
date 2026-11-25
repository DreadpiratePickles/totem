// No long-lived key is left in freed heap. Replaces the test binary's global operator delete with one that,
// while a needle is armed, looks for it in the block being freed. Left out of sanitizer builds, whose own
// operator new and delete checks it would turn off.
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define TOTEM_SANITIZED
#endif
#endif
#if !defined(__SANITIZE_ADDRESS__) && !defined(TOTEM_SANITIZED)
#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#if defined(__APPLE__)
#include <malloc/malloc.h>
#else
#include <malloc.h>
#endif

#include "boards/sim/sim_board.hpp"
#include "core/mesh/contact_card.hpp"
#include "core/mesh/mem_contact_store.hpp"
#include "core/mesh/mem_conversation_store.hpp"
#include "core/mesh/session.hpp"
#include "core/mesh/sim_mesh_adapter.hpp"
#include "core/services/mesh_service.hpp"
#include "fixtures/seeded_entropy.hpp"

namespace {
const uint8_t* g_needle = nullptr;  // 32 bytes
std::size_t g_scanned = 0, g_hits = 0;

void scanAndFree(void* p) noexcept {
    if (p && g_needle) {
#if defined(__APPLE__)
        const std::size_t n = malloc_size(p);
#else
        const std::size_t n = malloc_usable_size(p);
#endif
        ++g_scanned;
        const auto* b = static_cast<const uint8_t*>(p);
        for (std::size_t i = 0; i + 32 <= n; ++i)
            if (std::memcmp(b + i, g_needle, 32) == 0) {
                ++g_hits;
                break;
            }
    }
    std::free(p);
}
}  // namespace

void* operator new(std::size_t n) {
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { scanAndFree(p); }
void operator delete(void* p, std::size_t) noexcept { scanAndFree(p); }

namespace {
using namespace totem;
using mesh::PeerSessions;
using Bytes = std::vector<uint8_t>;

constexpr uint64_t kT0 = 1'000'000;

crypto::Key32 linkKey() {
    crypto::Key32 k{};
    for (size_t i = 0; i < k.size(); ++i) k[i] = static_cast<uint8_t>(63 + i * 13);
    return k;
}

struct Node {
    mesh::Identity id;
    fixtures::SeededEntropy rng;
    std::unique_ptr<PeerSessions> s;
    Node(uint64_t identity, uint64_t seed) : id(fixtures::identity(identity)), rng(seed) {
        s = std::make_unique<PeerSessions>(id, linkKey(), rng);
    }
};

void handshake(Node& a, Node& b) {
    const Bytes c = b.s->receive(a.id.pub, a.s->initiate(b.id.pub, kT0), kT0).reply;
    const Bytes h1 = a.s->receive(b.id.pub, c, kT0).reply;
    const Bytes h2 = b.s->receive(a.id.pub, h1, kT0).reply;
    ASSERT_TRUE(a.s->receive(b.id.pub, h2, kT0).established);
    const auto f = a.s->seal(b.id.pub, {1}, false, kT0);
    ASSERT_TRUE(f && b.s->receive(a.id.pub, *f, kT0).established);
}

// Runs `body` with the needle armed and returns the freed blocks that still held it.
template <class F>
size_t leaks(const crypto::Key32& secret, F body) {
    const crypto::Key32 copy = secret;
    g_scanned = g_hits = 0;
    g_needle = copy.data();
    body();
    g_needle = nullptr;
    EXPECT_GT(g_scanned, 0u);
    return g_hits;
}
}  // namespace

TEST(SessionHeap, TheProbeSeesALeak) {
    EXPECT_EQ(leaks(linkKey(), [] {
        const auto k = linkKey();
        Bytes v(k.begin(), k.end());
    }), 1u);
}

TEST(SessionHeap, AHandshakeLeavesNoKeyInFreedHeap) {
    Node a(11, 1), b(22, 2);
    EXPECT_EQ(leaks(linkKey(), [&] { handshake(a, b); }), 0u);
    Node c(33, 3), d(44, 4);
    EXPECT_EQ(leaks(c.id.priv, [&] { handshake(c, d); }), 0u);
    Node e(55, 5), f(66, 6);
    EXPECT_EQ(leaks(crypto::x25519Shared(e.id.priv, f.id.pub), [&] { handshake(e, f); }), 0u);
    Node g(77, 7), h(88, 8);
    EXPECT_EQ(leaks(linkKey(), [&] {
        handshake(g, h);
        for (int i = 0; i < 40; ++i) g.s->seal(h.id.pub, {1, 2, 3}, true, kT0);
        g.s->forget(h.id.id);
        g.s.reset();
        h.s.reset();
    }), 0u);
}

TEST(SessionHeap, AForgedFrameLeavesNoKeyInFreedHeap) {
    Node a(11, 1), b(22, 2);
    for (size_t size : {mesh::kHelloSize, mesh::kHandshake1Size, mesh::kHandshake2Size}) {
        Bytes junk(size, 0);
        junk[0] = mesh::kSessionVersion;
        junk[1] = size == mesh::kHelloSize ? 0 : size == mesh::kHandshake1Size ? 2 : 3;
        EXPECT_EQ(leaks(linkKey(), [&] { b.s->receive(a.id.pub, junk, kT0); }), 0u);
        EXPECT_EQ(leaks(b.id.priv, [&] { b.s->receive(a.id.pub, junk, kT0); }), 0u);
    }
}

TEST(SessionHeap, TheServiceLeavesNoKeyInFreedHeap) {
    const mesh::Identity me = fixtures::identity(1);
    auto run = [&] {
        fixtures::SeededEntropy rng(1);
        ferrum::Bus bus;
        boards::SimBoard board;
        ServiceContext ctx{bus, board};
        mesh::MemContactStore cs;
        mesh::MemConversationStore ms;
        mesh::SimMeshAdapter adapter{me.id};
        mesh::RadioArbiter radio;
        radio.setStack(&adapter);
        auto svc = std::make_unique<MeshService>(me, cs, ms, radio);
        svc->setLinkKey(linkKey(), rng);
        svc->start(ctx);
        const mesh::Identity peer = fixtures::identity(2);
        svc->onNfcCard(mesh::encodeCard(peer.pub, peer.id, "p"));
        svc->send(peer.id, "bound");
        svc->send(fixtures::identity(3).id, "unbound");
        svc->tick(kT0);
    };
    EXPECT_EQ(leaks(linkKey(), run), 0u);
    EXPECT_EQ(leaks(me.priv, run), 0u);
}

#endif  // not sanitized
