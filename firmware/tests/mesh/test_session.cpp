// Per-peer mesh sessions, without radio or bus. The vectors for the Noise core are in crypto/test_noise.cpp.
#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/mesh/session.hpp"
#include "fixtures/seeded_entropy.hpp"

namespace {
using namespace totem;
using mesh::PeerSessions;
using Bytes = std::vector<uint8_t>;

constexpr uint64_t kT0 = 1'000'000;

crypto::Key32 psk(uint8_t v = 9) {
    crypto::Key32 k{};
    k.fill(v);
    return k;
}

struct Node {
    mesh::Identity id;
    fixtures::SeededEntropy rng;
    std::unique_ptr<PeerSessions> s;
    Node(const mesh::Identity& i, uint64_t seed, crypto::Key32 key = psk()) : id(i), rng(seed) { boot(key); }
    void boot(crypto::Key32 key = psk()) { s = std::make_unique<PeerSessions>(id, key, rng); }
};

// low.pub < high.pub, so `low` wins a simultaneous open.
struct Duo {
    Node low, high;
    uint64_t now = kT0;
    Duo() : Duo(std::minmax(fixtures::identity(11), fixtures::identity(22), byPub)) {}

    PeerSessions::Rx toHigh(const Bytes& f) { return high.s->receive(low.id.pub, f, now); }
    PeerSessions::Rx toLow(const Bytes& f) { return low.s->receive(high.id.pub, f, now); }

    // All four frames of a handshake started by `low`, undelivered beyond what produces the next one.
    struct Trace {
        Bytes hello, challenge, hs1, hs2;
    };
    Trace trace() {
        Trace t;
        t.hello = low.s->initiate(high.id.pub, now);
        t.challenge = toHigh(t.hello).reply;
        t.hs1 = toLow(t.challenge).reply;
        t.hs2 = toHigh(t.hs1).reply;
        return t;
    }
    // Full handshake plus the first transport frame, so both sides can send.
    void connect() {
        const Trace t = trace();
        ASSERT_TRUE(toLow(t.hs2).established);
        const auto f = low.s->seal(high.id.pub, {}, false, now);
        ASSERT_TRUE(f);
        ASSERT_TRUE(toHigh(*f).established);
    }
    Bytes fromLow(const Bytes& plain) { return low.s->seal(high.id.pub, plain, true, now).value_or(Bytes{}); }
    Bytes fromHigh(const Bytes& plain) { return high.s->seal(low.id.pub, plain, true, now).value_or(Bytes{}); }
    bool worksBothWays() {
        const auto a = toHigh(fromLow({1}));
        const auto b = toLow(fromHigh({2}));
        return a.payload == Bytes{1} && b.payload == Bytes{2};
    }

private:
    static bool byPub(const mesh::Identity& a, const mesh::Identity& b) { return a.pub < b.pub; }
    // Copies, because std::minmax returns references to the temporaries.
    explicit Duo(std::pair<mesh::Identity, mesh::Identity> p) : low(p.first, 100), high(p.second, 200) {}
};

// The pair MAC, recomputed here from the documented layout, to get past it and test what is behind it.
// Only the two ends can compute it; this borrows `to`'s private key.
Bytes withMac(Bytes frame, const mesh::Identity& to, const mesh::PublicKey& from) {
    const std::string label = "TOTEM mesh v3 pair mac";
    Bytes in(label.begin(), label.end());
    for (const auto& part : {psk(), crypto::x25519Shared(to.priv, from), std::min(to.pub, from), std::max(to.pub, from)})
        in.insert(in.end(), part.begin(), part.end());
    const crypto::Hash64 h = crypto::blake2b(in);
    crypto::Key32 k{};
    std::copy_n(h.begin(), k.size(), k.begin());
    Bytes covered(to.pub.begin(), to.pub.end());
    covered.insert(covered.end(), frame.begin(), frame.end());
    const crypto::Mac16 m = crypto::blake2bMac(k, covered);
    frame.insert(frame.end(), m.begin(), m.end());
    return frame;
}

bool silent(const PeerSessions::Rx& r) { return r.reply.empty() && !r.established && !r.payload; }
}  // namespace

TEST(Session, HandshakeThenTrafficBothWaysWithTheDocumentedSizes) {
    Duo d;
    const auto t = d.trace();
    EXPECT_EQ(t.hello.size(), mesh::kHelloSize);
    EXPECT_EQ(t.challenge.size(), mesh::kChallengeSize);
    EXPECT_EQ(t.hs1.size(), mesh::kHandshake1Size);
    EXPECT_EQ(t.hs2.size(), mesh::kHandshake2Size);
    EXPECT_EQ(mesh::kHelloSize, 26u);
    EXPECT_EQ(mesh::kChallengeSize, 34u);
    EXPECT_EQ(mesh::kHandshake1Size, 126u);
    EXPECT_EQ(mesh::kHandshake2Size, 74u);
    EXPECT_EQ(mesh::kTransportOverhead, 26u);
    for (const Bytes& f : {t.hello, t.challenge, t.hs1, t.hs2}) EXPECT_EQ(f[0], mesh::kSessionVersion);

    // The responder may not send until the initiator has proved it is live.
    EXPECT_FALSE(d.high.s->hasSession(d.low.id.pub));
    EXPECT_TRUE(d.toLow(t.hs2).established);
    const Bytes f = d.fromLow({7, 7});
    ASSERT_EQ(f.size(), 2 + mesh::kTransportOverhead);
    const auto rx = d.toHigh(f);
    EXPECT_TRUE(rx.established);
    EXPECT_EQ(rx.payload, (Bytes{7, 7}));
    EXPECT_TRUE(d.worksBothWays());
    EXPECT_EQ(d.low.s->initiatingCount(), 0u);
    EXPECT_EQ(d.high.s->respondingCount(), 0u);
}

TEST(Session, LosingAnyOneFrameIsRecoveredByTick) {
    for (int lost = 0; lost < 5; ++lost) {
        Duo d;
        int frame = 0;
        bool delivered = false;
        auto keep = [&] { return frame++ != lost; };
        // Runs one frame through to the end of whatever exchange it starts.
        auto run = [&](Bytes f) {
            bool up = true;  // low to high
            while (!f.empty() && keep()) {
                const auto r = up ? d.toHigh(f) : d.toLow(f);
                if (up && r.payload) delivered = true;
                f = r.reply;
                if (!up && r.established) f = d.fromLow({5});
                up = !up;
            }
        };
        run(d.low.s->initiate(d.high.id.pub, d.now));
        for (int i = 0; i < 4 && !delivered; ++i) {
            d.now += PeerSessions::kRetryMs;
            for (const auto& o : d.low.s->tick(d.now)) run(o.bytes);
            if (d.low.s->hasSession(d.high.id.pub) && !delivered) run(d.fromLow({5}));
        }
        EXPECT_TRUE(delivered) << "lost frame " << lost;
        EXPECT_TRUE(d.worksBothWays()) << "lost frame " << lost;
    }
}

TEST(Session, AnUnansweredHandshakeStopsAndIsWiped) {
    Duo d;
    size_t sent = d.low.s->initiate(d.high.id.pub, d.now).empty() ? 0 : 1;
    EXPECT_TRUE(d.low.s->initiate(d.high.id.pub, d.now).empty());  // one at a time
    for (int i = 0; i < 100; ++i) {
        d.now += 1000;
        sent += d.low.s->tick(d.now).size();
    }
    EXPECT_EQ(sent, static_cast<size_t>(PeerSessions::kMaxSends));
    EXPECT_EQ(d.low.s->initiatingCount(), 0u);
    EXPECT_EQ(d.low.s->peerCount(), 0u);
}

TEST(Session, ARebootedResponderIsReachedAgainByTheSameAttempt) {
    Duo d;
    const Bytes hello = d.low.s->initiate(d.high.id.pub, d.now);
    const Bytes hs1 = d.toLow(d.toHigh(hello).reply).reply;
    d.high.boot();  // its token secret is gone
    EXPECT_TRUE(silent(d.toHigh(hs1)));
    bool up = false;
    for (int i = 0; i < PeerSessions::kMaxSends && !up; ++i) {
        d.now += PeerSessions::kRetryMs;
        for (const auto& o : d.low.s->tick(d.now)) {
            const auto c = d.toHigh(o.bytes);
            if (c.reply.empty()) continue;
            const auto h = d.toLow(c.reply);
            up = d.toLow(d.toHigh(h.reply).reply).established;
        }
    }
    EXPECT_TRUE(up);
}

TEST(Session, TamperingWithAnyByteOfAnyFrameChangesNothing) {
    Duo d;
    const Bytes hello = d.low.s->initiate(d.high.id.pub, d.now);
    auto eachFlip = [](const Bytes& f, auto deliver) {
        for (size_t i = 0; i < f.size(); ++i)
            for (uint8_t bit : {0x01, 0x80}) {
                Bytes bad = f;
                bad[i] ^= bit;
                EXPECT_TRUE(silent(deliver(bad))) << "byte " << i;
            }
        Bytes longer = f;
        longer.push_back(0);
        EXPECT_TRUE(silent(deliver(longer)));
        for (size_t n = 0; n < f.size(); ++n)
            EXPECT_TRUE(silent(deliver(Bytes(f.begin(), f.begin() + static_cast<std::ptrdiff_t>(n))))) << n;
    };
    auto high = [&](const Bytes& f) { return d.toHigh(f); };
    auto low = [&](const Bytes& f) { return d.toLow(f); };
    eachFlip(hello, high);
    const Bytes challenge = d.toHigh(hello).reply;
    eachFlip(challenge, low);
    const Bytes hs1 = d.toLow(challenge).reply;
    eachFlip(hs1, high);
    EXPECT_EQ(d.high.s->dhMessages(), 0u);
    const Bytes hs2 = d.toHigh(hs1).reply;
    eachFlip(hs2, low);
    EXPECT_EQ(d.low.s->dhMessages(), 0u);
    ASSERT_TRUE(d.toLow(hs2).established);
    const Bytes tf = d.fromLow({1, 2, 3});
    eachFlip(tf, high);
    EXPECT_FALSE(d.high.s->hasSession(d.low.id.pub));
    EXPECT_EQ(d.toHigh(tf).payload, (Bytes{1, 2, 3}));  // the untouched frame still works
}

TEST(Session, TransportReplayIsRefusedAndReorderIsAccepted) {
    Duo d;
    d.connect();
    std::vector<Bytes> f;
    for (uint8_t i = 0; i < 20; ++i) f.push_back(d.fromLow({i}));
    for (int i : {3, 0, 2, 1}) EXPECT_EQ(d.toHigh(f[size_t(i)]).payload, Bytes{uint8_t(i)});
    for (int i : {0, 1, 2, 3}) EXPECT_TRUE(silent(d.toHigh(f[size_t(i)]))) << i;
    EXPECT_TRUE(d.toHigh(f[19]).payload);  // next epoch
    EXPECT_EQ(d.toHigh(f[5]).payload, Bytes{5});  // one epoch back is still readable
    EXPECT_TRUE(silent(d.toHigh(f[5])));
    EXPECT_TRUE(silent(d.toHigh(f[19])));
    // Reflection: a node never accepts its own frame as the peer's.
    EXPECT_TRUE(silent(d.toLow(d.fromLow({1}))));
}

TEST(Session, OldEpochKeysAreGone) {
    Duo d;
    d.connect();
    std::vector<Bytes> f;
    for (uint8_t i = 0; i < 48; ++i) f.push_back(d.fromLow({i}));
    ASSERT_TRUE(d.toHigh(f[1]).payload);
    ASSERT_TRUE(d.toHigh(f[20]).payload);  // epoch 1
    ASSERT_TRUE(d.toHigh(f[2]).payload);   // epoch 0 is the older epoch, still held
    ASSERT_TRUE(d.toHigh(f[40]).payload);  // epoch 2: epoch 0 is wiped, epoch 1 is the older one
    EXPECT_TRUE(silent(d.toHigh(f[3])));
    ASSERT_TRUE(d.toHigh(f[21]).payload);
    // Time alone also wipes the older epoch.
    d.now += PeerSessions::kPreviousEpochMs;
    d.high.s->tick(d.now);
    EXPECT_TRUE(silent(d.toHigh(f[22])));
    EXPECT_TRUE(d.toHigh(f[41]).payload);
}

TEST(Session, ABurstOfLossIsSurvivedUpToTheBoundAndAForgedFarCounterDoesNoHarm) {
    Duo d;
    d.connect();
    for (int i = 0; i < 110; ++i) d.fromLow({0});
    EXPECT_TRUE(d.toHigh(d.fromLow({1})).payload);
    // A far-future counter that does not verify must not move the receiver's keys.
    const Bytes good = d.fromLow({2});
    Bytes forged = good;
    forged[6] = 0x7F;
    EXPECT_TRUE(silent(d.toHigh(forged)));
    EXPECT_EQ(d.toHigh(good).payload, Bytes{2});
    // Beyond the bound: refused, and needsHandshake() says so once nothing has come back.
    for (uint32_t i = 0; i < PeerSessions::kEpochMessages * (PeerSessions::kMaxEpochSkip + 1); ++i) d.fromLow({0});
    EXPECT_TRUE(silent(d.toHigh(d.fromLow({3}))));
    d.now += PeerSessions::kUnansweredMs;
    EXPECT_TRUE(d.low.s->needsHandshake(d.high.id.pub, d.now));
    d.connect();
    EXPECT_TRUE(d.worksBothWays());
}

TEST(Session, WrongLinkKeyGetsNoAnswerAndNoDiffieHellman) {
    Duo d;
    Node outsider(d.low.id, 5, psk(8));  // even with the right static key
    const Bytes hello = outsider.s->initiate(d.high.id.pub, d.now);
    ASSERT_FALSE(hello.empty());
    EXPECT_TRUE(silent(d.toHigh(hello)));
    // And the other way round.
    const Bytes good = d.low.s->initiate(d.high.id.pub, d.now);
    Node other(d.high.id, 6, psk(8));
    EXPECT_TRUE(silent(other.s->receive(d.low.id.pub, good, d.now)));
    EXPECT_EQ(d.high.s->dhMessages() + other.s->dhMessages(), 0u);
}

TEST(Session, ALinkKeyHolderCannotImpersonateAPeer) {
    Duo d;
    // Mallory knows the link key and low's public key, and transmits under low's id.
    mesh::Identity fake = fixtures::identity(666);
    fake.pub = d.low.id.pub;
    fake.id = d.low.id.id;
    Node mallory(fake, 7);
    const Bytes hello = mallory.s->initiate(d.high.id.pub, d.now);
    ASSERT_FALSE(hello.empty());
    EXPECT_TRUE(silent(d.toHigh(hello)));  // not even a Challenge
    // Nor with a Challenge that was meant for low.
    const Bytes challenge = d.toHigh(d.low.s->initiate(d.high.id.pub, d.now)).reply;
    ASSERT_FALSE(challenge.empty());
    EXPECT_TRUE(silent(mallory.s->receive(d.high.id.pub, challenge, d.now)));
    EXPECT_EQ(d.high.s->dhMessages(), 0u);
    EXPECT_EQ(d.high.s->respondingCount(), 0u);
    EXPECT_EQ(d.high.s->peerCount(), 0u);
    // Nor answer in the peer's place.
    Node d2(d.low.id, 8);
    mesh::Identity fakeHigh = fixtures::identity(667);
    fakeHigh.pub = d.high.id.pub;
    fakeHigh.id = d.high.id.id;
    Node m2(fakeHigh, 9);
    const Bytes h = d2.s->initiate(d.high.id.pub, d.now);
    EXPECT_TRUE(silent(m2.s->receive(d.low.id.pub, h, d.now)));  // it cannot check our Hello
    const Bytes theirs = m2.s->initiate(d.low.id.pub, d.now);
    EXPECT_TRUE(silent(d2.s->receive(d.high.id.pub, theirs, d.now)));
    // Behind the MAC: with a Challenge of its own it still cannot read message 1.
    Bytes c{mesh::kSessionVersion, 1};
    c.insert(c.end(), h.begin() + 2, h.begin() + 10);
    c.insert(c.end(), 8, 0x5A);
    const Bytes m1 = d2.s->receive(d.high.id.pub, withMac(c, d.low.id, d.high.id.pub), d.now).reply;
    ASSERT_EQ(m1.size(), mesh::kHandshake1Size);
    const std::string label = "TOTEM mesh v3";
    Bytes prologue(label.begin(), label.end()), payload;
    prologue.insert(prologue.end(), 8, 0x5A);
    prologue.insert(prologue.end(), d.low.id.id.begin(), d.low.id.id.end());
    prologue.insert(prologue.end(), d.high.id.id.begin(), d.high.id.id.end());
    const Bytes noiseMsg(m1.begin() + 10, m1.end() - 16);
    auto fakeSide = crypto::noise::IKpsk2::responder(prologue, fakeHigh.priv, d.high.id.pub, psk());
    EXPECT_FALSE(fakeSide.readMessage1(payload, noiseMsg, nullptr));
    auto realSide = crypto::noise::IKpsk2::responder(prologue, d.high.id.priv, d.high.id.pub, psk());
    EXPECT_TRUE(realSide.readMessage1(payload, noiseMsg, nullptr));
}

TEST(Session, AHandshakeWhoseStaticIsNotTheClaimedPeersIsRefused) {
    // Behind the pair MAC: suppose it is valid. Mallory holds the link key and her own valid key pair, and
    // sends a perfectly good message 1 of her own under low's identity. Token and Noise message are valid.
    Duo d;
    const mesh::Identity mallory = fixtures::identity(666);
    Bytes hello{mesh::kSessionVersion, 0, 1, 2, 3, 4, 5, 6, 7, 8};
    const Bytes challenge = d.toHigh(withMac(hello, d.high.id, d.low.id.pub)).reply;
    ASSERT_EQ(challenge.size(), mesh::kChallengeSize);
    const Bytes token(challenge.begin() + 10, challenge.begin() + 18);
    auto message1 = [&](const mesh::Identity& who) {
        const std::string label = "TOTEM mesh v3";
        Bytes prologue(label.begin(), label.end());
        prologue.insert(prologue.end(), token.begin(), token.end());
        prologue.insert(prologue.end(), d.low.id.id.begin(), d.low.id.id.end());
        prologue.insert(prologue.end(), d.high.id.id.begin(), d.high.id.id.end());
        auto hs = crypto::noise::IKpsk2::initiator(prologue, who.priv, who.pub, d.high.id.pub, psk());
        Bytes msg, f{mesh::kSessionVersion, 2};
        EXPECT_TRUE(hs.writeMessage1(msg, fixtures::identity(12345).priv, {9, 9, 9, 9}));
        f.insert(f.end(), token.begin(), token.end());
        f.insert(f.end(), msg.begin(), msg.end());
        return withMac(f, d.high.id, d.low.id.pub);
    };
    EXPECT_TRUE(silent(d.toHigh(message1(mallory))));
    EXPECT_EQ(d.high.s->peerCount(), 0u);
    EXPECT_FALSE(d.toHigh(message1(d.low.id)).reply.empty());  // only the static key was wrong
}

TEST(Session, ABadHandshake2DoesNotSpoilAnAttempt) {
    Duo d;
    const auto t = d.trace();
    for (int i = 0; i < PeerSessions::kMaxHandshake2Tries - 1; ++i) {
        Bytes bad(t.hs2.begin(), t.hs2.end() - 16);
        bad[40] ^= static_cast<uint8_t>(1 + i);
        EXPECT_TRUE(silent(d.toLow(withMac(bad, d.low.id, d.high.id.pub))));
    }
    EXPECT_TRUE(d.toLow(t.hs2).established);
    EXPECT_TRUE(d.worksBothWays());
}

TEST(Session, ARecordingOfTheLastHandshakeDoesNotDisturbTheNextOne) {
    Duo d;
    const auto old = d.trace();
    ASSERT_TRUE(d.toLow(old.hs2).established);
    d.low.boot();
    d.now += PeerSessions::kReplyGapMs;
    const Bytes hello = d.low.s->initiate(d.high.id.pub, d.now);
    EXPECT_TRUE(silent(d.toLow(old.challenge)));  // answers another Hello
    const Bytes challenge = d.toHigh(hello).reply;
    const Bytes hs1 = d.toLow(challenge).reply;
    ASSERT_FALSE(hs1.empty());
    EXPECT_TRUE(silent(d.toLow(challenge)));  // one Handshake1 per Challenge
    EXPECT_TRUE(silent(d.toLow(old.hs2)));
    EXPECT_EQ(d.low.s->dhMessages(), 0u);
    EXPECT_TRUE(d.toLow(d.toHigh(hs1).reply).established);
    d.now += PeerSessions::kReplyGapMs;
    EXPECT_TRUE(silent(d.toHigh(old.hs1)));  // only the Handshake1 that is pending is answered again
    EXPECT_FALSE(d.toHigh(hs1).reply.empty());
}

TEST(Session, TokensAreBoundToThePeer) {
    Node hub(fixtures::identity(1), 1), p(fixtures::identity(2), 2), q(fixtures::identity(3), 3);
    const Bytes cp = hub.s->receive(p.id.pub, p.s->initiate(hub.id.pub, kT0), kT0).reply;
    const Bytes cq = hub.s->receive(q.id.pub, q.s->initiate(hub.id.pub, kT0), kT0).reply;
    ASSERT_EQ(cp.size(), mesh::kChallengeSize);
    ASSERT_EQ(cq.size(), mesh::kChallengeSize);
    EXPECT_NE(Bytes(cp.begin() + 10, cp.begin() + 18), Bytes(cq.begin() + 10, cq.begin() + 18));
}

TEST(Session, AReflectedControlFrameIsRefused) {
    // Behavioural: nothing here knows how the MAC is laid out.
    Duo d;
    const Bytes hello = d.high.s->initiate(d.low.id.pub, d.now);  // high does not win, so it would answer a Hello
    EXPECT_TRUE(silent(d.high.s->receive(d.low.id.pub, hello, d.now)));
    const Bytes challenge = d.toLow(hello).reply;
    ASSERT_FALSE(challenge.empty());
    EXPECT_TRUE(silent(d.low.s->receive(d.high.id.pub, challenge, d.now)));
    const Bytes hs1 = d.toHigh(challenge).reply;
    ASSERT_FALSE(hs1.empty());
    EXPECT_TRUE(silent(d.high.s->receive(d.low.id.pub, hs1, d.now)));
    const Bytes hs2 = d.toLow(hs1).reply;
    ASSERT_FALSE(hs2.empty());
    EXPECT_TRUE(silent(d.low.s->receive(d.high.id.pub, hs2, d.now)));
    EXPECT_TRUE(d.toHigh(hs2).established);
}

TEST(Session, AChallengeOfAnotherSizeIsRefused) {
    for (size_t extra : {0u, 1u, 7u, 8u, 9u, 56u, 57u, 64u}) {
        Duo d;
        const Bytes hello = d.low.s->initiate(d.high.id.pub, d.now);
        Bytes c{mesh::kSessionVersion, 1};
        c.insert(c.end(), hello.begin() + 2, hello.begin() + 10);
        c.insert(c.end(), 8 + extra, 0x5A);
        const Bytes answer = d.toLow(withMac(c, d.low.id, d.high.id.pub)).reply;
        EXPECT_EQ(!answer.empty(), extra % 8 == 0 && extra <= 56) << extra;
    }
}

TEST(Session, TheLowerKeyDoesNotAnswerWhileItIsOpening) {
    Duo d;
    const Bytes lowHello = d.low.s->initiate(d.high.id.pub, d.now);
    const Bytes highHello = d.high.s->initiate(d.low.id.pub, d.now);
    EXPECT_TRUE(silent(d.toLow(highHello)));
    EXPECT_FALSE(d.toHigh(lowHello).reply.empty());

    Duo e;  // the same at Handshake1
    const Bytes c = e.toLow(e.high.s->initiate(e.low.id.pub, e.now)).reply;
    const Bytes hs1 = e.toHigh(c).reply;
    ASSERT_FALSE(hs1.empty());
    ASSERT_FALSE(e.low.s->initiate(e.high.id.pub, e.now).empty());
    EXPECT_TRUE(silent(e.toLow(hs1)));
    EXPECT_EQ(e.low.s->dhMessages(), 0u);
}

TEST(Session, ARecordedHandshakeNeverCostsADiffieHellmanNorMakesASession) {
    Duo d;
    const auto t = d.trace();
    ASSERT_TRUE(d.toLow(t.hs2).established);
    const Bytes tf = d.fromLow({1});
    ASSERT_TRUE(d.toHigh(tf).payload);
    const uint32_t dh = d.high.s->dhMessages();
    EXPECT_EQ(dh, 1u);

    // Same boot: token still valid, frame already seen.
    EXPECT_TRUE(silent(d.toHigh(t.hs1)));
    // Same boot, every later moment: token dead.
    for (int i = 0; i < 20; ++i) {
        d.now += PeerSessions::kTokenSlotMs / 2;
        d.high.s->tick(d.now);
        EXPECT_TRUE(silent(d.toHigh(t.hs1)));
    }
    EXPECT_EQ(d.high.s->dhMessages(), dh);
    EXPECT_TRUE(d.worksBothWays());

    // After a reboot of either side.
    d.high.boot();
    EXPECT_TRUE(silent(d.toHigh(t.hs1)));
    EXPECT_TRUE(silent(d.toHigh(tf)));
    EXPECT_EQ(d.high.s->dhMessages(), 0u);
    d.low.boot();
    EXPECT_TRUE(silent(d.toLow(t.challenge)));
    EXPECT_TRUE(silent(d.toLow(t.hs2)));
    EXPECT_EQ(d.low.s->dhMessages(), 0u);

    // A recorded Hello buys at most one Challenge per gap, no state and no Diffie-Hellman.
    int replies = 0;
    const uint64_t start = d.now;
    for (int i = 0; i < 400; ++i) {
        replies += d.toHigh(t.hello).reply.empty() ? 0 : 1;
        d.now += 100;
    }
    EXPECT_LE(replies, static_cast<int>((d.now - start) / PeerSessions::kReplyGapMs) + 1);
    EXPECT_EQ(d.high.s->peerCount(), 0u);
    EXPECT_EQ(d.high.s->dhMessages(), 0u);

    // Through all of which the honest peer connects, with the recordings still playing.
    const Bytes hello = d.low.s->initiate(d.high.id.pub, d.now);
    for (const Bytes& f : {t.hello, t.hs1, tf}) d.toHigh(f);
    const Bytes challenge = d.toHigh(hello).reply;
    for (const Bytes& f : {t.challenge, t.hs2}) EXPECT_TRUE(silent(d.toLow(f)));
    const Bytes hs1 = d.toLow(challenge).reply;
    for (const Bytes& f : {t.hello, t.hs1, tf}) EXPECT_TRUE(silent(d.toHigh(f)));
    const Bytes hs2 = d.toHigh(hs1).reply;
    EXPECT_TRUE(silent(d.toLow(t.hs2)));
    EXPECT_TRUE(d.toLow(hs2).established);
    EXPECT_TRUE(d.toHigh(d.fromLow({1})).established);
    EXPECT_TRUE(d.worksBothWays());
    EXPECT_EQ(d.high.s->dhMessages(), 1u);
}

TEST(Session, ARetriedHandshake1IsAnsweredWithTheSameBytesAtABoundedRate) {
    Duo d;
    const auto t = d.trace();
    EXPECT_TRUE(silent(d.toHigh(t.hs1)));  // too soon
    int replies = 0;
    for (int i = 0; i < 300; ++i) {
        d.now += 100;
        d.high.s->tick(d.now);
        const auto r = d.toHigh(t.hs1);
        if (!r.reply.empty()) {
            ++replies;
            EXPECT_EQ(r.reply, t.hs2);
        }
    }
    EXPECT_GE(replies, 1);
    EXPECT_LE(replies, static_cast<int>(PeerSessions::kResponderHalfOpenMs / PeerSessions::kReplyGapMs));
    EXPECT_EQ(d.high.s->dhMessages(), 1u);
    EXPECT_EQ(d.high.s->respondingCount(), 0u);  // expired and wiped
}

TEST(Session, FloodOfForgedFramesDoesNothing) {
    Duo d;
    fixtures::SeededEntropy rng(4242);
    for (int i = 0; i < 3000; ++i) {
        const size_t sizes[] = {mesh::kHelloSize, mesh::kChallengeSize, mesh::kHandshake1Size,
                                mesh::kHandshake2Size, 60};
        Bytes f(sizes[size_t(i) % 5]);
        ASSERT_TRUE(rng.fill(f.data(), f.size()));
        f[0] = mesh::kSessionVersion;
        f[1] = static_cast<uint8_t>(i % 5);
        EXPECT_TRUE(silent(d.toHigh(f)));
    }
    EXPECT_EQ(d.high.s->dhMessages(), 0u);
    EXPECT_EQ(d.high.s->peerCount(), 0u);
}

TEST(Session, OnlyTheContactItselfCanSpendItsDiffieHellmanBudget) {
    Duo d;
    // Somebody else's static key under low's name buys nothing at all.
    for (int i = 0; i < 60; ++i) {
        mesh::Identity fake = fixtures::identity(1000 + uint64_t(i));
        fake.pub = d.low.id.pub;
        fake.id = d.low.id.id;
        Node m(fake, 2000 + uint64_t(i));
        EXPECT_TRUE(silent(d.toHigh(m.s->initiate(d.high.id.pub, d.now))));
        d.now += 100;
    }
    EXPECT_EQ(d.high.s->dhMessages(), 0u);
    EXPECT_EQ(d.high.s->pairDerivations(), 1u);

    // A bound contact itself, opening over and over from new power cycles.
    int tried = 0;
    const uint64_t start = d.now;
    for (int i = 0; i < 60; ++i) {
        Node m(d.low.id, 2000 + uint64_t(i));
        const Bytes c = d.toHigh(m.s->initiate(d.high.id.pub, d.now)).reply;
        if (!c.empty()) {
            d.toHigh(m.s->receive(d.high.id.pub, c, d.now).reply);
            ++tried;
        }
        d.now += 100;
    }
    EXPECT_GE(tried, 1);
    EXPECT_LE(d.high.s->dhMessages(),
              PeerSessions::kDhBurst + (d.now - start) / PeerSessions::kDhRefillMs + 1);
    // One token, many ephemerals: the token is not single use, so the budget is what holds.
    d.now += 60000;
    d.high.s->tick(d.now);
    d.now += PeerSessions::kReplyGapMs;
    const uint32_t before = d.high.s->dhMessages();
    Bytes challenge;
    for (size_t i = 0; i < 40; ++i) {
        Node m(d.low.id, 6000);  // the same seed gives the same Hello, so one Challenge serves them all
        const Bytes hello = m.s->initiate(d.high.id.pub, d.now);
        if (i == 0) challenge = d.toHigh(hello).reply;
        Bytes skip(64 * (i + 1));  // ...and a different ephemeral
        ASSERT_TRUE(m.rng.fill(skip.data(), skip.size()));
        const Bytes hs1 = m.s->receive(d.high.id.pub, challenge, d.now).reply;
        ASSERT_FALSE(hs1.empty());
        d.toHigh(hs1);
    }
    EXPECT_EQ(d.high.s->dhMessages() - before, PeerSessions::kDhBurst);

    // An honest peer still connects at once.
    Node honest(fixtures::identity(77), 78);
    const Bytes c = d.high.s->receive(honest.id.pub, honest.s->initiate(d.high.id.pub, d.now), d.now).reply;
    const Bytes hs1 = honest.s->receive(d.high.id.pub, c, d.now).reply;
    const Bytes hs2 = d.high.s->receive(honest.id.pub, hs1, d.now).reply;
    EXPECT_TRUE(honest.s->receive(d.high.id.pub, hs2, d.now).established);
    const auto first = honest.s->seal(d.high.id.pub, {1}, false, d.now);
    ASSERT_TRUE(first);
    EXPECT_TRUE(d.high.s->receive(honest.id.pub, *first, d.now).established);
}

TEST(Session, SimultaneousOpenConvergesInEveryDeliveryOrder) {
    // Both open at once; frames of each direction may be delivered in any interleaving.
    for (uint32_t order = 0; order < 64; ++order) {
        Duo d;
        std::vector<Bytes> up{d.low.s->initiate(d.high.id.pub, d.now)};
        std::vector<Bytes> down{d.high.s->initiate(d.low.id.pub, d.now)};
        auto pump = [&](uint32_t bits) {
            for (int step = 0; step < 40 && !(up.empty() && down.empty()); ++step) {
                const bool goUp = down.empty() || (!up.empty() && ((bits >> (step % 6)) & 1));
                auto& q = goUp ? up : down;
                const Bytes f = q.front();
                q.erase(q.begin());
                const auto r = goUp ? d.toHigh(f) : d.toLow(f);
                if (!r.reply.empty()) (goUp ? down : up).push_back(r.reply);
                if (r.established) {
                    const Bytes first = goUp ? d.fromHigh({9}) : d.fromLow({9});
                    (goUp ? down : up).push_back(first);
                }
            }
        };
        pump(order);
        for (int i = 0; i < 6; ++i) {
            d.now += PeerSessions::kRetryMs;
            for (const auto& o : d.low.s->tick(d.now)) up.push_back(o.bytes);
            for (const auto& o : d.high.s->tick(d.now)) down.push_back(o.bytes);
            pump(order);
        }
        ASSERT_TRUE(d.low.s->hasSession(d.high.id.pub)) << order;
        ASSERT_TRUE(d.high.s->hasSession(d.low.id.pub)) << order;
        EXPECT_TRUE(d.worksBothWays()) << order;
        d.now += 2 * PeerSessions::kPreviousSessionMs;  // only the agreed session is left
        d.low.s->tick(d.now);
        d.high.s->tick(d.now);
        EXPECT_TRUE(d.worksBothWays()) << order;
        EXPECT_EQ(d.low.s->initiatingCount() + d.high.s->initiatingCount(), 0u) << order;
    }
}

TEST(Session, TwoCompletedHandshakesSettleOnTheLowerKeysSession) {
    // The winner's tie-break is bypassed on purpose: high's handshake finishes first but its
    // confirmation is delayed until low's has finished too.
    Duo d;
    const Bytes hh = d.high.s->initiate(d.low.id.pub, d.now);
    const Bytes hc = d.toLow(hh).reply;
    const Bytes h1 = d.toHigh(hc).reply;
    const Bytes h2 = d.toLow(h1).reply;  // low holds an unconfirmed session
    d.now += PeerSessions::kRetryMs;     // no confirmation seen, so low may start its own
    const auto t = d.trace();
    ASSERT_TRUE(d.toLow(t.hs2).established);
    ASSERT_TRUE(d.toHigh(h2).established);
    const Bytes viaHigh = d.fromHigh({1});
    const Bytes viaLow = d.fromLow({2});
    EXPECT_EQ(d.toHigh(viaLow).payload, Bytes{2});
    EXPECT_EQ(d.toLow(viaHigh).payload, Bytes{1});
    for (int i = 0; i < 4; ++i) {
        EXPECT_TRUE(d.worksBothWays());
        d.now += PeerSessions::kPreviousSessionMs;
        d.low.s->tick(d.now);
        d.high.s->tick(d.now);
    }
    EXPECT_TRUE(d.worksBothWays());
}

TEST(Session, SurvivesARandomLossyReorderingDuplicatingChannel) {
    for (uint64_t seed = 0; seed < 25; ++seed) {
        Duo d;
        fixtures::SeededEntropy rng(9000 + seed);
        auto roll = [&] {
            uint8_t b = 0;
            EXPECT_TRUE(rng.fill(&b, 1));
            return b;
        };
        std::vector<std::pair<bool, Bytes>> air;  // true = low to high
        auto put = [&](bool up, const Bytes& f) {
            if (f.empty() || roll() < 64) return;  // 25 % loss
            air.emplace_back(up, f);
            if (roll() < 40) air.emplace_back(up, f);
        };
        std::set<Bytes> seenAtHigh, seenAtLow;
        uint8_t n = 0;
        for (int step = 0; step < 600; ++step) {
            d.now += 100;
            for (const auto& o : d.low.s->tick(d.now)) put(true, o.bytes);
            for (const auto& o : d.high.s->tick(d.now)) put(false, o.bytes);
            if (step % 10 == 0) {
                for (bool up : {true, false}) {
                    Node& me = up ? d.low : d.high;
                    const auto& peer = up ? d.high.id.pub : d.low.id.pub;
                    if (auto f = me.s->seal(peer, {n, uint8_t(step >> 8), uint8_t(step)}, true, d.now)) put(up, *f);
                    if (me.s->needsHandshake(peer, d.now)) put(up, me.s->initiate(peer, d.now));
                }
                ++n;
            }
            while (!air.empty() && roll() < 160) {
                const size_t k = roll() % air.size();
                const auto [up, f] = air[k];
                air.erase(air.begin() + static_cast<std::ptrdiff_t>(k));
                const auto r = up ? d.toHigh(f) : d.toLow(f);
                put(!up, r.reply);
                if (r.payload && !r.payload->empty())
                    EXPECT_TRUE((up ? seenAtHigh : seenAtLow).insert(*r.payload).second) << "delivered twice";
            }
        }
        EXPECT_GT(seenAtHigh.size(), 5u) << seed;
        EXPECT_GT(seenAtLow.size(), 5u) << seed;
        EXPECT_LE(d.low.s->peerCount(), 1u);
    }
}

TEST(Session, HalfOpenAndSessionCountsAreCapped) {
    Node hub(fixtures::identity(1), 1);
    std::vector<std::unique_ptr<Node>> peers;
    for (uint64_t i = 0; i < PeerSessions::kMaxPeers + 4; ++i)
        peers.push_back(std::make_unique<Node>(fixtures::identity(300 + i), 400 + i));
    uint64_t now = kT0;

    size_t started = 0;
    for (auto& p : peers) started += hub.s->initiate(p->id.pub, now).empty() ? 0 : 1;
    EXPECT_EQ(started, PeerSessions::kMaxInitiating);
    EXPECT_EQ(hub.s->initiatingCount(), PeerSessions::kMaxInitiating);
    hub.boot();

    // Unconfirmed responders.
    size_t most = 0;
    for (size_t i = 0; i < peers.size(); ++i) {
        auto& p = *peers[i];
        now += PeerSessions::kDhRefillMs;  // stay inside the Diffie-Hellman budget: this is the cap test
        const Bytes c = hub.s->receive(p.id.pub, p.s->initiate(hub.id.pub, now), now).reply;
        if (c.empty()) continue;
        hub.s->receive(p.id.pub, p.s->receive(hub.id.pub, c, now).reply, now);
        most = std::max(most, hub.s->respondingCount());
    }
    EXPECT_EQ(most, PeerSessions::kMaxResponding);
    hub.boot();
    for (auto& p : peers) p->boot();

    // Completed sessions: the least recently used one makes room.
    for (auto& p : peers) {
        now += PeerSessions::kReplyGapMs;
        const Bytes c = hub.s->receive(p->id.pub, p->s->initiate(hub.id.pub, now), now).reply;
        const Bytes h2 = hub.s->receive(p->id.pub, p->s->receive(hub.id.pub, c, now).reply, now).reply;
        ASSERT_TRUE(p->s->receive(hub.id.pub, h2, now).established);
        ASSERT_TRUE(hub.s->receive(p->id.pub, *p->s->seal(hub.id.pub, {1}, false, now), now).established);
        EXPECT_LE(hub.s->peerCount(), PeerSessions::kMaxPeers);
    }
    EXPECT_EQ(hub.s->peerCount(), PeerSessions::kMaxPeers);
    EXPECT_FALSE(hub.s->hasSession(peers.front()->id.pub));
    EXPECT_TRUE(hub.s->hasSession(peers.back()->id.pub));
}

TEST(Session, LifetimeIsBoundedByMessagesAndByTime) {
    {
        Duo d;
        d.connect();
        for (uint32_t i = 1; i < PeerSessions::kRekeyAfterMessages; ++i) {
            ASSERT_FALSE(d.low.s->needsHandshake(d.high.id.pub, d.now)) << i;
            ASSERT_TRUE(d.toHigh(d.low.s->seal(d.high.id.pub, {1}, false, d.now).value()).payload);
        }
        EXPECT_TRUE(d.low.s->needsHandshake(d.high.id.pub, d.now));  // soft limit: still usable
        for (uint32_t i = PeerSessions::kRekeyAfterMessages; i < PeerSessions::kMaxMessages; ++i)
            ASSERT_TRUE(d.low.s->seal(d.high.id.pub, {1}, false, d.now));
        EXPECT_FALSE(d.low.s->seal(d.high.id.pub, {1}, false, d.now));
    }
    {
        Duo d;
        d.connect();
        const Bytes late = d.fromLow({1});
        d.now += PeerSessions::kRekeyAfterMs;
        EXPECT_TRUE(d.low.s->needsHandshake(d.high.id.pub, d.now));
        EXPECT_TRUE(d.low.s->seal(d.high.id.pub, {1}, false, d.now));
        d.now = kT0 + PeerSessions::kSessionLifetimeMs;
        EXPECT_FALSE(d.low.s->seal(d.high.id.pub, {1}, false, d.now));  // even before tick
        EXPECT_TRUE(silent(d.toHigh(late)));
        d.low.s->tick(d.now);
        EXPECT_EQ(d.low.s->peerCount(), 0u);
    }
}

TEST(Session, AnAnsweredSessionIsNotReplaced) {
    Duo d;
    d.connect();
    ASSERT_TRUE(d.toHigh(d.fromLow({1})).payload);
    ASSERT_TRUE(d.toLow(d.fromHigh({2})).payload);
    d.now += PeerSessions::kUnansweredMs;
    EXPECT_FALSE(d.low.s->needsHandshake(d.high.id.pub, d.now));
    EXPECT_TRUE(d.high.s->needsHandshake(d.low.id.pub, d.now));  // its frame was the last one
}

TEST(Session, WithoutEntropyNothingIsSent) {
    const mesh::Identity me = fixtures::identity(1), peer = fixtures::identity(2);
    fixtures::FailingEntropy none;
    PeerSessions s(me, psk(), none);
    EXPECT_TRUE(s.initiate(peer.pub, kT0).empty());
    EXPECT_EQ(s.peerCount(), 0u);
    Node p(peer, 3);
    const Bytes hello = p.s->initiate(me.pub, kT0);
    ASSERT_FALSE(hello.empty());
    EXPECT_TRUE(silent(s.receive(peer.pub, hello, kT0)));
}

TEST(Session, ForgetWipesAndTheOldSessionIsDead) {
    Duo d;
    d.connect();
    const Bytes f = d.fromLow({1});
    d.high.s->forget(d.low.id.id);
    EXPECT_EQ(d.high.s->peerCount(), 0u);
    EXPECT_TRUE(silent(d.toHigh(f)));
    EXPECT_FALSE(d.high.s->seal(d.low.id.pub, {1}, true, d.now));
    d.low.s->retain([](const mesh::PublicKey&) { return false; });
    EXPECT_EQ(d.low.s->peerCount(), 0u);
}

TEST(Session, ReplacementKeepsTheOldSessionReadableBriefly) {
    Duo d;
    d.connect();
    const Bytes inFlight = d.fromHigh({4});
    d.now += 2 * PeerSessions::kCollisionMs;
    d.connect();
    EXPECT_EQ(d.toLow(inFlight).payload, Bytes{4});
    const Bytes inFlight2 = d.fromHigh({5});
    d.now += 2 * PeerSessions::kCollisionMs;
    d.connect();
    d.now += PeerSessions::kPreviousSessionMs;
    d.low.s->tick(d.now);
    EXPECT_TRUE(silent(d.toLow(inFlight2)));
    EXPECT_TRUE(d.worksBothWays());
}
