// MeshService over per-peer sessions: two (or three) whole services joined by a controllable channel.
#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/mesh/contact_card.hpp"
#include "core/mesh/mem_contact_store.hpp"
#include "core/mesh/mem_conversation_store.hpp"
#include "core/mesh/radio_arbiter.hpp"
#include "core/mesh/session.hpp"
#include "core/mesh/sim_mesh_adapter.hpp"
#include "core/mesh/wire.hpp"
#include "core/services/mesh_service.hpp"
#include "core/services/service.hpp"
#include "fixtures/seeded_entropy.hpp"

namespace {
using namespace totem;
using Bytes = std::vector<uint8_t>;

constexpr uint64_t kT0 = 1'000'000;

// SimBoard with a clock the test owns.
struct ManualBoard final : hal::IBoard {
    struct Clock final : hal::IClock {
        uint64_t* t;
        explicit Clock(uint64_t* p) : t(p) {}
        uint64_t now_ms() override { return *t; }
    };
    boards::SimBoard sim;
    Clock clk;
    explicit ManualBoard(uint64_t* t) : clk(t) {}
    hal::IClock& clock() override { return clk; }
    hal::IDisplay& display() override { return sim.display(); }
    hal::ITouch& touch() override { return sim.touch(); }
    hal::ICrown& crown() override { return sim.crown(); }
    hal::IHaptics& haptics() override { return sim.haptics(); }
};

crypto::Key32 linkKey(uint8_t v = 9) {
    crypto::Key32 k{};
    k.fill(v);
    return k;
}

struct Peer {
    mesh::Identity id;
    uint64_t* now;
    mesh::MemContactStore cs;
    mesh::MemConversationStore ms;
    fixtures::SeededEntropy rng;
    ferrum::Bus bus;
    ManualBoard board;
    ServiceContext ctx{bus, board};
    mesh::SimMeshAdapter adapter;
    mesh::RadioArbiter radio;
    std::unique_ptr<MeshService> svc;
    std::vector<std::string> topics;

    Peer(uint64_t identity, uint64_t* clock, crypto::IEntropy* entropy = nullptr, crypto::Key32 key = linkKey())
        : id(fixtures::identity(identity)), now(clock), rng(identity * 7919), board(clock), adapter(id.id) {
        radio.setStack(&adapter);
        svc = std::make_unique<MeshService>(id, cs, ms, radio);
        svc->setLinkKey(key, entropy ? *entropy : rng);
        svc->start(ctx);
        for (const char* t : {"mesh.message", "mesh.contact", "mesh.delivery"})
            bus.subscribe(t, [this](const ferrum::Event& e) { topics.push_back(e.topic); });
    }
    void tap(const Peer& other) { svc->onNfcCard(mesh::encodeCard(other.id.pub, other.id.id, "peer")); }
    // Everything a power cycle loses. Contacts and conversations are stored elsewhere and survive.
    void reboot() {
        svc = std::make_unique<MeshService>(id, cs, ms, radio);
        svc->setLinkKey(linkKey(), rng);
        svc->start(ctx);  // replaces the old command handlers and receive callback
    }
    void hear(const mesh::PeerId& from, const Bytes& f) {
        adapter.injectInbound(from, f);
        adapter.poll();
    }
    mesh::Delivery lastOut() const {
        for (auto all = ms.all(); !all.empty(); all.pop_back())
            if (all.back().dir == mesh::Dir::Out) return all.back().delivery;
        ADD_FAILURE() << "no outbound message";
        return mesh::Delivery::Failed;
    }
    std::vector<std::string> inbox() const {
        std::vector<std::string> out;
        for (const auto& m : ms.all())
            if (m.dir == mesh::Dir::In) out.push_back(m.body);
        return out;
    }
};

struct Air {
    uint64_t now = kT0;
    Peer a{11, &now}, b{22, &now};
    std::vector<Bytes> log;                         // everything transmitted, either way
    std::function<bool(size_t)> lose = [](size_t) { return false; };  // by log index

    explicit Air(bool bound = true) {
        if (!bound) return;
        a.tap(b);
        b.tap(a);
        a.topics.clear();
        b.topics.clear();
    }
    // Delivers until the air is quiet.
    void settle() {
        for (int i = 0; i < 100; ++i) {
            auto fa = a.adapter.takeOutbound();
            auto fb = b.adapter.takeOutbound();
            if (fa.empty() && fb.empty()) return;
            for (auto& [to, f] : fa) carry(f, a, b);
            for (auto& [to, f] : fb) carry(f, b, a);
        }
        ADD_FAILURE() << "the two nodes never stop transmitting";
    }
    void step(uint64_t ms) {
        now += ms;
        a.svc->tick(now);
        b.svc->tick(now);
        settle();
    }
    void say(Peer& from, Peer& to, const std::string& body) {
        ASSERT_EQ(from.svc->send(to.id.id, body), MeshService::kSendOk);
    }

private:
    void carry(const Bytes& f, Peer& from, Peer& to) {
        log.push_back(f);
        if (!lose(log.size() - 1)) to.hear(from.id.id, f);
    }
};

Bytes v2(const Peer& to, mesh::FrameType type, mesh::MsgId id, const std::string& body, mesh::PeerId claimed) {
    crypto::Nonce24 n{};
    n.fill(static_cast<uint8_t>(id));
    return mesh::encodeSecure({mesh::kCurrentVersion, type, id, claimed, to.id.id, 0, body}, linkKey(), n);
}
}  // namespace

TEST(MeshServiceSession, BoundContactsTalkOverVersion3Only) {
    Air air;
    air.say(air.a, air.b, "the ridge at dawn");
    EXPECT_EQ(air.a.lastOut(), mesh::Delivery::Queued);  // not on the air yet: there is no session
    air.settle();
    EXPECT_EQ(air.a.lastOut(), mesh::Delivery::Acked);
    EXPECT_EQ(air.b.inbox(), std::vector<std::string>{"the ridge at dawn"});
    air.say(air.b, air.a, "ok");
    air.settle();
    EXPECT_EQ(air.b.lastOut(), mesh::Delivery::Acked);
    EXPECT_EQ(air.a.inbox(), std::vector<std::string>{"ok"});
    ASSERT_FALSE(air.log.empty());
    const std::string secret = "ridge";
    for (const Bytes& f : air.log) {
        EXPECT_EQ(f[0], mesh::kSessionVersion);
        EXPECT_EQ(std::search(f.begin(), f.end(), secret.begin(), secret.end()), f.end());
    }
    // Hello, Challenge, Handshake1, Handshake2, text, ack; then text, ack on the same session.
    EXPECT_EQ(air.log.size(), 8u);
    // A contact that existed is not announced again, and nothing else is.
    EXPECT_EQ(air.b.topics, (std::vector<std::string>{"mesh.message", "mesh.message", "mesh.delivery", "mesh.delivery"}));
}

TEST(MeshServiceSession, ALongestBodyFitsOneLoRaFrame) {
    Air air;
    const std::string body(mesh::kMaxBody, 'z');
    air.say(air.a, air.b, body);
    air.settle();
    EXPECT_EQ(air.b.inbox(), std::vector<std::string>{body});
    size_t longest = 0;
    for (const Bytes& f : air.log) longest = std::max(longest, f.size());
    EXPECT_EQ(longest, 32 + mesh::kMaxBody + mesh::kTransportOverhead);
    EXPECT_EQ(longest, 238u);
    EXPECT_LE(longest, 255u);
    EXPECT_EQ(air.a.svc->send(air.b.id.id, body + "z"), MeshService::kSendBodyTooLong);
}

TEST(MeshServiceSession, LosingAnyOneFrameStillDeliversExactlyOnce) {
    for (size_t lost = 0; lost < 6; ++lost) {
        Air air;
        air.lose = [lost](size_t i) { return i == lost; };
        air.say(air.a, air.b, "once");
        air.settle();
        for (int i = 0; i < 8 && air.a.lastOut() != mesh::Delivery::Acked; ++i) air.step(MeshService::kAckTimeoutMs);
        EXPECT_EQ(air.a.lastOut(), mesh::Delivery::Acked) << "lost " << lost;
        EXPECT_EQ(air.b.inbox(), std::vector<std::string>{"once"}) << "lost " << lost;
    }
}

TEST(MeshServiceSession, AnAbsentPeerCostsABoundedNumberOfFramesAndFailsTheMessage) {
    Air air;
    air.lose = [](size_t) { return true; };
    for (int i = 0; i < 5; ++i) air.say(air.a, air.b, "m" + std::to_string(i));
    air.settle();
    for (int i = 0; i < 200; ++i) air.step(500);
    EXPECT_EQ(air.log.size(), static_cast<size_t>(mesh::PeerSessions::kMaxSends));
    for (const auto& m : air.a.ms.all()) EXPECT_EQ(m.delivery, mesh::Delivery::Failed);
}

TEST(MeshServiceSession, TimeSpentWaitingForASessionIsNotTakenFromTheMessagesRetries) {
    Air air;
    bool deaf = true, dropped = false;
    air.lose = [&](size_t i) {
        const Bytes& f = air.log[i];
        if (deaf) return true;
        const bool text = f[1] == static_cast<uint8_t>(mesh::SessionFrame::Transport);
        if (text && !dropped) return dropped = true;  // the first text frame is lost as well
        return false;
    };
    air.say(air.a, air.b, "patience");
    air.settle();
    for (int i = 0; i < 2; ++i) air.step(MeshService::kAckTimeoutMs);
    deaf = false;
    for (int i = 0; i < 4; ++i) air.step(MeshService::kAckTimeoutMs);
    EXPECT_TRUE(dropped);
    EXPECT_EQ(air.a.lastOut(), mesh::Delivery::Acked);
    EXPECT_EQ(air.b.inbox(), std::vector<std::string>{"patience"});
}

TEST(MeshServiceSession, SeveralMessagesWaitForOneHandshake) {
    Air air;
    for (int i = 0; i < 4; ++i) air.say(air.a, air.b, "m" + std::to_string(i));
    EXPECT_EQ(air.a.adapter.takeOutbound().size(), 1u);  // one Hello, then lost
    for (int i = 0; i < 4; ++i) air.step(MeshService::kAckTimeoutMs / 2);
    EXPECT_EQ(air.b.inbox(), (std::vector<std::string>{"m0", "m1", "m2", "m3"}));
    for (const auto& m : air.a.ms.all()) EXPECT_EQ(m.delivery, mesh::Delivery::Acked);
}

TEST(MeshServiceSession, SimultaneousOpenDeliversBothOnce) {
    Air air;
    air.say(air.a, air.b, "from a");
    air.say(air.b, air.a, "from b");
    air.settle();
    for (int i = 0; i < 4; ++i) air.step(MeshService::kAckTimeoutMs);
    EXPECT_EQ(air.a.lastOut(), mesh::Delivery::Acked);
    EXPECT_EQ(air.b.lastOut(), mesh::Delivery::Acked);
    EXPECT_EQ(air.a.inbox(), std::vector<std::string>{"from b"});
    EXPECT_EQ(air.b.inbox(), std::vector<std::string>{"from a"});
}

TEST(MeshServiceSession, APeerThatRebootedIsReachedWithinTheRetries) {
    Air air;
    air.say(air.a, air.b, "before");
    air.settle();
    air.b.reboot();
    air.now += 60000;
    air.say(air.a, air.b, "after");
    air.settle();
    EXPECT_EQ(air.a.lastOut(), mesh::Delivery::Sent);  // on the dead session
    for (int i = 0; i < 4; ++i) air.step(MeshService::kAckTimeoutMs);
    EXPECT_EQ(air.a.lastOut(), mesh::Delivery::Acked);
    EXPECT_EQ(air.b.inbox(), (std::vector<std::string>{"before", "after"}));
    // And the rebooted side may open first.
    air.a.reboot();
    air.say(air.a, air.b, "again");
    air.settle();
    EXPECT_EQ(air.a.lastOut(), mesh::Delivery::Acked);
}

TEST(MeshServiceSession, AStaticKeyThatIsNotABoundContactGetsNothing) {
    // B tapped A's card; A never tapped B's. B holds the link key.
    Air air(false);
    air.b.tap(air.a);
    air.say(air.b, air.a, "hello?");
    air.settle();
    for (int i = 0; i < 8; ++i) air.step(MeshService::kAckTimeoutMs);
    EXPECT_EQ(air.b.lastOut(), mesh::Delivery::Failed);
    EXPECT_TRUE(air.a.adapter.takeOutbound().empty());
    EXPECT_TRUE(air.a.cs.list().empty());  // no contact is invented
    EXPECT_TRUE(air.a.topics.empty());
    EXPECT_TRUE(air.a.ms.all().empty());
    for (const Bytes& f : air.log) EXPECT_EQ(f[1], static_cast<uint8_t>(mesh::SessionFrame::Hello));

    // The same when A knows B only as an unverified placeholder, or with an unverified key.
    mesh::Contact c;
    c.id = air.b.id.id;
    c.name = "placeholder";
    air.a.cs.add(c);
    air.say(air.b, air.a, "hello??");
    air.settle();
    c.pub = air.b.id.pub;
    air.a.cs.add(c);
    air.step(MeshService::kAckTimeoutMs);
    EXPECT_TRUE(air.a.ms.all().empty());
    EXPECT_EQ(air.a.cs.get(c.id)->trust, mesh::Trust::Unverified);
    // Tapping the card is what makes it work, within the same retries.
    air.a.tap(air.b);
    air.step(MeshService::kAckTimeoutMs);
    EXPECT_EQ(air.a.inbox(), std::vector<std::string>{"hello??"});
}

TEST(MeshServiceSession, ASharedKeyFrameClaimingABoundPeerIsRefused) {
    Air air;
    auto attack = [&](const char* when) {
        const size_t before = air.a.ms.all().size();
        air.a.hear(air.b.id.id, v2(air.a, mesh::FrameType::Text, 501, "send the code", air.b.id.id));
        air.a.hear(air.b.id.id, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Text, 502, air.b.id.id,
                                              air.a.id.id, 0, "send the code"}));
        EXPECT_EQ(air.a.ms.all().size(), before) << when;
        EXPECT_TRUE(air.a.adapter.takeOutbound().empty()) << when;
    };
    attack("before any session");
    air.say(air.a, air.b, "hi");
    air.settle();
    attack("with a session");
    // A forged shared-key ack must not mark a message delivered.
    air.lose = [](size_t) { return true; };
    air.say(air.a, air.b, "important");
    air.settle();
    const mesh::MsgId id = air.a.ms.all().back().id;
    air.a.hear(air.b.id.id, v2(air.a, mesh::FrameType::Ack, id, "", air.b.id.id));
    EXPECT_EQ(air.a.lastOut(), mesh::Delivery::Sent);
    // Not after the session is gone either: a reboot is not a downgrade.
    air.a.reboot();
    attack("after a reboot");
    air.now += 10 * mesh::PeerSessions::kSessionLifetimeMs;
    air.a.svc->tick(air.now);
    attack("after the session expired");
}

TEST(MeshServiceSession, ABoundPeerIsNeverSentASharedKeyFrame) {
    Air air;
    air.lose = [](size_t) { return true; };
    air.say(air.a, air.b, "secret");
    air.settle();
    for (int i = 0; i < 10; ++i) air.step(MeshService::kAckTimeoutMs);
    for (const Bytes& f : air.log) EXPECT_EQ(f[0], mesh::kSessionVersion);
}

TEST(MeshServiceSession, UnboundPeersKeepTheSharedKeyFrame) {
    Air air(false);
    air.say(air.a, air.b, "hello stranger");
    air.settle();
    EXPECT_EQ(air.a.lastOut(), mesh::Delivery::Acked);
    EXPECT_EQ(air.b.inbox(), std::vector<std::string>{"hello stranger"});
    for (const Bytes& f : air.log) EXPECT_EQ(f[0], mesh::kSecureVersion);
    // Plaintext is refused from them as well.
    air.b.hear(air.a.id.id, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Text, 77, air.a.id.id,
                                          air.b.id.id, 0, "plain"}));
    EXPECT_EQ(air.b.inbox().size(), 1u);
    EXPECT_TRUE(air.b.adapter.takeOutbound().empty());
    // A third peer, bound, does not change that.
    Peer c{33, &air.now};
    air.a.tap(c);
    air.say(air.a, air.b, "still here");
    air.settle();
    EXPECT_EQ(air.b.inbox().size(), 2u);
}

TEST(MeshServiceSession, InnerFrameMustNameTheAuthenticatedPeer) {
    // B's session keys are in the hands of B itself, which lies about who wrote the text.
    Air air;
    fixtures::SeededEntropy rng(77);
    mesh::PeerSessions evil(air.b.id, linkKey(), rng);
    const auto& A = air.a.id;
    auto toA = [&](const Bytes& f) {
        air.a.hear(air.b.id.id, f);
        auto out = air.a.adapter.takeOutbound();
        return out.empty() ? Bytes{} : out[0].second;
    };
    const Bytes c = toA(evil.initiate(A.pub, air.now));
    const Bytes h2 = toA(evil.receive(A.pub, c, air.now).reply);
    ASSERT_TRUE(evil.receive(A.pub, h2, air.now).established);
    auto inner = [&](const mesh::PeerId& from, const mesh::PeerId& to, mesh::MsgId id) {
        return *evil.seal(A.pub, mesh::encode({mesh::kCurrentVersion, mesh::FrameType::Text, id, from, to, 0, "x"}),
                          false, air.now);
    };
    const mesh::PeerId victim = fixtures::identity(44).id;
    EXPECT_TRUE(toA(inner(victim, A.id, 1)).empty());
    EXPECT_TRUE(toA(inner(air.b.id.id, victim, 2)).empty());
    EXPECT_TRUE(toA(*evil.seal(A.pub, {1, 2, 3}, false, air.now)).empty());  // not a frame at all
    EXPECT_TRUE(air.a.ms.all().empty());
    EXPECT_EQ(air.a.cs.get(victim), nullptr);
    // The transport sender must match too: B's frame relayed under another bound contact's id.
    Peer other{55, &air.now};
    air.a.tap(other);
    air.a.hear(other.id.id, inner(air.b.id.id, A.id, 3));
    EXPECT_TRUE(air.a.ms.all().empty());
    EXPECT_FALSE(toA(inner(air.b.id.id, A.id, 4)).empty());  // the honest one is acked
    EXPECT_EQ(air.a.inbox().size(), 1u);
}

TEST(MeshServiceSession, ReplayedFramesProduceNothing) {
    Air air;
    air.say(air.a, air.b, "one");
    air.settle();
    air.say(air.b, air.a, "two");
    air.settle();
    const auto recorded = air.log;
    const size_t msgsA = air.a.ms.all().size(), msgsB = air.b.ms.all().size();
    size_t sent = 0;
    for (int round = 0; round < 20; ++round) {
        air.now += 100;
        for (const Bytes& f : recorded) {
            air.a.hear(air.b.id.id, f);
            air.b.hear(air.a.id.id, f);
        }
        sent += air.a.adapter.takeOutbound().size() + air.b.adapter.takeOutbound().size();
    }
    EXPECT_LE(sent, 2u);  // at most one 34-byte Challenge per node per 4 s, for the recorded Hello
    EXPECT_EQ(air.a.ms.all().size(), msgsA);
    EXPECT_EQ(air.b.ms.all().size(), msgsB);
    air.say(air.a, air.b, "still fine");
    air.settle();
    EXPECT_EQ(air.a.lastOut(), mesh::Delivery::Acked);
}

TEST(MeshServiceSession, NothingRecordedWorksAfterAPowerCycleWithAnEmptyLog) {
    Air air;
    air.say(air.a, air.b, "one");
    air.settle();
    air.say(air.b, air.a, "two");
    air.settle();
    auto recorded = air.log;
    // A version 2 text from the same person, recorded before the two were bound.
    recorded.push_back(v2(air.b, mesh::FrameType::Text, 900, "old", air.a.id.id));
    Peer b{22, &air.now};  // same identity, nothing in RAM
    b.rng = fixtures::SeededEntropy(987);  // a TRNG does not repeat itself
    b.reboot();
    b.tap(air.a);
    b.topics.clear();
    for (int i = 0; i < 300; ++i) {
        air.now += 1000;
        b.svc->tick(air.now);
        for (const Bytes& f : recorded) b.hear(air.a.id.id, f);
    }
    EXPECT_TRUE(b.ms.all().empty());
    EXPECT_TRUE(b.topics.empty());
    size_t challenges = 0;
    for (auto& [to, f] : b.adapter.takeOutbound()) {
        EXPECT_EQ(f.size(), mesh::kChallengeSize);
        ++challenges;
    }
    EXPECT_LE(challenges, 300000 / mesh::PeerSessions::kReplyGapMs + 1);
}

TEST(MeshServiceSession, AnotherLinkKeyHolderCannotSpeakAsABoundContact) {
    // Mallory is a whole node of the same mesh: same link key, B's id and B's public key, not B's private key.
    Air air;
    Peer m{666, &air.now};
    m.id.pub = air.b.id.pub;
    m.id.id = air.b.id.id;
    m.reboot();
    m.tap(air.a);
    mesh::SimMeshAdapter asB{air.b.id.id};
    m.radio.setStack(&asB);
    m.reboot();
    ASSERT_EQ(m.svc->send(air.a.id.id, "this is B"), MeshService::kSendOk);
    air.a.topics.clear();
    size_t exchanged = 0;
    for (int i = 0; i < 12; ++i) {
        for (auto& [to, f] : asB.takeOutbound()) {
            air.a.hear(air.b.id.id, f);
            ++exchanged;
        }
        for (auto& [to, f] : air.a.adapter.takeOutbound()) {
            asB.injectInbound(air.a.id.id, f);
            asB.poll();
        }
        air.now += MeshService::kAckTimeoutMs;
        m.svc->tick(air.now);
        air.a.svc->tick(air.now);
    }
    EXPECT_GT(exchanged, 1u);  // it really got as far as Handshake1
    air.a.hear(air.b.id.id, v2(air.a, mesh::FrameType::Text, 901, "this is B", air.b.id.id));
    EXPECT_TRUE(air.a.ms.all().empty());
    EXPECT_TRUE(air.a.topics.empty());
    EXPECT_EQ(m.lastOut(), mesh::Delivery::Failed);
    // And the real B is not locked out.
    air.say(air.b, air.a, "this is really B");
    air.settle();
    EXPECT_EQ(air.a.inbox(), std::vector<std::string>{"this is really B"});
}

TEST(MeshServiceSession, AnAllZeroLinkKeyIsRefusedAndMeansNoPlaintextEither) {
    uint64_t now = kT0;
    fixtures::SeededEntropy rng(1);
    boards::SimBoard board;
    ferrum::Bus bus;
    ServiceContext ctx{bus, board};
    mesh::MemContactStore cs;
    mesh::MemConversationStore ms;
    mesh::SimMeshAdapter adapter{fixtures::identity(1).id};
    mesh::RadioArbiter radio;
    radio.setStack(&adapter);
    MeshService svc(fixtures::identity(1), cs, ms, radio);
    EXPECT_FALSE(svc.setLinkKey(crypto::Key32{}, rng));
    EXPECT_FALSE(svc.hasLinkKey());
    svc.start(ctx);
    svc.send(fixtures::identity(2).id, "x");
    svc.tick(now);
    EXPECT_TRUE(adapter.takeOutbound().empty());
    // A refused key does not replace a good one.
    EXPECT_TRUE(svc.setLinkKey(linkKey(), rng));
    EXPECT_FALSE(svc.setLinkKey(crypto::Key32{}, rng));
    EXPECT_TRUE(svc.hasLinkKey());
    svc.start(ctx);
    svc.send(fixtures::identity(2).id, "x");
    const auto out = adapter.takeOutbound();
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].second[0], mesh::kSecureVersion);
}

namespace {
// Destroys a T built in plain storage and reports whether `secret` is still in its bytes.
template <class T, class Build>
bool survivesDestruction(const crypto::Key32& secret, Build build) {
    alignas(T) static unsigned char raw[sizeof(T)];
    std::fill(std::begin(raw), std::end(raw), static_cast<unsigned char>(0));
    T* t = build(raw);
    const bool there = std::search(std::begin(raw), std::end(raw), secret.begin(), secret.end()) != std::end(raw);
    EXPECT_TRUE(there) << "the probe does not see the secret even while it is live";
    t->~T();
    return std::search(std::begin(raw), std::end(raw), secret.begin(), secret.end()) != std::end(raw);
}
}  // namespace

TEST(MeshServiceSession, KeysDoNotOutliveTheService) {
    fixtures::SeededEntropy rng(1);
    mesh::MemContactStore cs;
    mesh::MemConversationStore ms;
    mesh::RadioArbiter radio;
    const mesh::Identity id = fixtures::identity(1);
    auto build = [&](unsigned char* raw) {
        auto* s = new (raw) MeshService(id, cs, ms, radio);
        s->setLinkKey(linkKey(0x77), rng);
        return s;
    };
    EXPECT_FALSE((survivesDestruction<MeshService>(linkKey(0x77), build)));
    EXPECT_FALSE((survivesDestruction<MeshService>(id.priv, build)));
    EXPECT_FALSE((survivesDestruction<mesh::Identity>(
        id.priv, [&](unsigned char* raw) { return new (raw) mesh::Identity(id); })));
}

TEST(MeshServiceSession, FloodFromAnOutsiderTransmitsAndStoresNothing) {
    Air air;
    fixtures::SeededEntropy rng(31337);
    for (int i = 0; i < 2000; ++i) {
        uint8_t n = 0;
        ASSERT_TRUE(rng.fill(&n, 1));
        Bytes f(n);
        ASSERT_TRUE(rng.fill(f.data(), f.size()));
        if (f.size() > 1) {
            f[0] = static_cast<uint8_t>(1 + i % 3);
            f[1] = static_cast<uint8_t>(i % 6);
        }
        mesh::PeerId stranger{};
        ASSERT_TRUE(rng.fill(stranger.data(), stranger.size()));
        air.a.hear(i % 2 ? air.b.id.id : stranger, f);
    }
    EXPECT_TRUE(air.a.adapter.takeOutbound().empty());
    EXPECT_EQ(air.a.cs.list().size(), 1u);
    EXPECT_TRUE(air.a.ms.all().empty());
    EXPECT_TRUE(air.a.topics.empty());
}

TEST(MeshServiceSession, InboundTrafficNeverTouchesTheContactOrTheBusCommands) {
    Air air;
    int privileged = 0;
    air.a.bus.registerHandler("system.wipe", ferrum::Tier::T2, [&](const ferrum::Command&) {
        ++privileged;
        return ferrum::CommandResult{0, {}};
    });
    const mesh::Contact before = *air.a.cs.get(air.b.id.id);
    air.say(air.b, air.a, "system.wipe");
    air.settle();
    const mesh::Contact after = *air.a.cs.get(air.b.id.id);
    EXPECT_EQ(air.a.inbox(), std::vector<std::string>{"system.wipe"});
    EXPECT_EQ(after.name, before.name);
    EXPECT_EQ(after.pub, before.pub);
    EXPECT_EQ(after.trust, before.trust);
    EXPECT_EQ(air.a.cs.list().size(), 1u);
    EXPECT_EQ(privileged, 0);
    EXPECT_EQ(air.a.topics, std::vector<std::string>{"mesh.message"});
}

TEST(MeshServiceSession, RevokingAContactEndsItsSession) {
    Air air;
    air.say(air.a, air.b, "hi");
    air.settle();
    air.say(air.b, air.a, "in flight");
    const Bytes inFlight = air.b.adapter.takeOutbound().at(0).second;
    air.a.cs.setTrust(air.b.id.id, mesh::Trust::Unverified);
    air.a.hear(air.b.id.id, inFlight);
    EXPECT_TRUE(air.a.inbox().empty());
    air.a.cs.setTrust(air.b.id.id, mesh::Trust::Verified);
    air.a.hear(air.b.id.id, inFlight);  // the session went with the trust
    EXPECT_TRUE(air.a.inbox().empty());
    EXPECT_TRUE(air.a.adapter.takeOutbound().empty());
}

TEST(MeshServiceSession, RevokingAContactWipesItsSessionOnTheNextTick) {
    Air air;
    air.say(air.a, air.b, "hi");
    air.settle();
    air.say(air.b, air.a, "in flight");
    const Bytes inFlight = air.b.adapter.takeOutbound().at(0).second;
    air.a.cs.setTrust(air.b.id.id, mesh::Trust::Unverified);
    air.a.svc->tick(air.now);  // nothing is heard in between
    air.a.cs.setTrust(air.b.id.id, mesh::Trust::Verified);
    air.a.hear(air.b.id.id, inFlight);
    EXPECT_TRUE(air.a.inbox().empty());
}

TEST(MeshServiceSession, WithoutEntropyABoundPeerIsSentNothing) {
    uint64_t now = kT0;
    fixtures::FailingEntropy none;
    Peer a{11, &now, &none}, b{22, &now};
    a.tap(b);
    b.tap(a);
    ASSERT_EQ(a.svc->send(b.id.id, "x"), MeshService::kSendOk);
    ASSERT_EQ(b.svc->send(a.id.id, "y"), MeshService::kSendOk);
    auto hello = b.adapter.takeOutbound();
    ASSERT_EQ(hello.size(), 1u);
    a.hear(b.id.id, hello[0].second);
    for (int i = 0; i < 10; ++i) a.svc->tick(now += MeshService::kAckTimeoutMs);
    EXPECT_TRUE(a.adapter.takeOutbound().empty());
    EXPECT_EQ(a.lastOut(), mesh::Delivery::Failed);
}

TEST(MeshServiceSession, AWrongLinkKeyIsSilence) {
    uint64_t now = kT0;
    Peer a{11, &now}, b{22, &now, nullptr, linkKey(8)};
    a.tap(b);
    b.tap(a);
    b.topics.clear();
    ASSERT_EQ(a.svc->send(b.id.id, "x"), MeshService::kSendOk);
    auto out = a.adapter.takeOutbound();
    ASSERT_EQ(out.size(), 1u);
    b.hear(a.id.id, out[0].second);
    EXPECT_TRUE(b.adapter.takeOutbound().empty());
    EXPECT_TRUE(b.topics.empty());
}

TEST(MeshServiceSession, AMessageIdIsNotReusedAcrossARebootOrBetweenSenders) {
    // Ids that always start at 1 make a rebooted sender's first text look like a retransmit (it is acked
    // and never shown), and drop the second of two senders' first texts as a collision.
    for (bool bound : {false, true}) {
        uint64_t now = kT0;
        Peer b{22, &now};
        for (uint64_t identity : {11, 11, 33}) {
            Peer a{identity, &now};
            a.rng = fixtures::SeededEntropy(now);  // a different power cycle
            a.reboot();
            if (bound) {
                a.tap(b);
                b.tap(a);
            }
            ASSERT_EQ(a.svc->send(b.id.id, "hi"), MeshService::kSendOk);
            for (int i = 0; i < 10; ++i) {
                for (auto& [to, f] : a.adapter.takeOutbound()) b.hear(a.id.id, f);
                for (auto& [to, f] : b.adapter.takeOutbound()) a.hear(b.id.id, f);
            }
            EXPECT_EQ(a.lastOut(), mesh::Delivery::Acked);
            now += 60000;
        }
        EXPECT_EQ(b.inbox().size(), 3u) << bound;
    }
}

TEST(MeshServiceSession, AnAgedSessionIsReplacedWithoutLosingAMessage) {
    Air air;
    air.say(air.a, air.b, "first");
    air.settle();
    const size_t before = air.log.size();
    air.now += mesh::PeerSessions::kRekeyAfterMs;
    air.say(air.a, air.b, "second");
    air.settle();
    EXPECT_EQ(air.a.lastOut(), mesh::Delivery::Acked);
    const auto type = [](const Bytes& f) { return static_cast<mesh::SessionFrame>(f[1]); };
    EXPECT_TRUE(std::any_of(air.log.begin() + static_cast<std::ptrdiff_t>(before), air.log.end(),
                            [&](const Bytes& f) { return type(f) == mesh::SessionFrame::Handshake2; }));
    // One side opens. The other only acked, and an ack never opens a session.
    EXPECT_EQ(std::count_if(air.log.begin() + static_cast<std::ptrdiff_t>(before), air.log.end(),
                            [&](const Bytes& f) { return type(f) == mesh::SessionFrame::Hello; }),
              1);
    air.now += mesh::PeerSessions::kRekeyAfterMs - 1;
    air.a.svc->tick(air.now);
    air.b.svc->tick(air.now);
    const size_t mid = air.log.size();
    air.say(air.b, air.a, "third");
    air.settle();
    EXPECT_EQ(air.b.lastOut(), mesh::Delivery::Acked);
    EXPECT_EQ(air.log.size(), mid + 2);  // on the replacement session: text and ack only
}
