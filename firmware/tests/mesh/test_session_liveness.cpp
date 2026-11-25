// Availability of per-peer sessions: whatever an attacker transmits, an honest peer still connects, and the
// node's own transmissions and Diffie-Hellman work stay bounded while it does. test_session.cpp covers what
// must not happen; this file covers what must.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/mesh/session.hpp"
#include "fixtures/seeded_entropy.hpp"

namespace {
using namespace totem;
using mesh::PeerSessions;
using Bytes = std::vector<uint8_t>;

constexpr uint64_t kT0 = 10'000'000;

crypto::Key32 psk() {
    crypto::Key32 k{};
    k.fill(9);
    return k;
}

struct Node {
    mesh::Identity id;
    fixtures::SeededEntropy rng;
    std::unique_ptr<PeerSessions> s;
    Node(uint64_t identity, uint64_t seed) : Node(fixtures::identity(identity), seed) {}
    Node(const mesh::Identity& i, uint64_t seed) : id(i), rng(seed) { boot(); }
    Node(const Node&) = delete;  // `s` refers to `rng`
    void boot() { s = std::make_unique<PeerSessions>(id, psk(), rng); }
};

// Hellos the same person sent in earlier power cycles, recorded off the air.
std::vector<Bytes> recordings(const mesh::Identity& from, const mesh::PublicKey& to, size_t n, uint64_t seed) {
    std::vector<Bytes> out;
    for (size_t i = 0; i < n; ++i) out.push_back(Node(from, seed + i).s->initiate(to, kT0 - 500'000));
    return out;
}

// An honest initiator trying to reach an honest responder over a lossless channel an attacker also hears
// and transmits on.
struct World {
    Node a{11, 1}, b;
    explicit World(uint64_t seedOfB = 2) : b(22, seedOfB) {}
    uint64_t now = kT0;
    size_t bTransmits = 0;
    bool tickB = true;
    std::function<void(World&)> attack = [](World&) {};                    // once per 50 ms step
    std::function<void(World&, const Bytes&, bool)> overhear = [](World&, const Bytes&, bool) {};  // before delivery
    std::function<uint64_t(uint64_t)> clockOfB = [](uint64_t t) { return t; };

    void fromB(const Bytes& f) {
        if (f.empty()) return;
        ++bTransmits;
        deliver(f, false);
    }
    void toB(const Bytes& f, const mesh::PublicKey& claimed) {
        const Bytes r = b.s->receive(claimed, f, clockOfB(now)).reply;
        if (claimed == a.id.pub) fromB(r);
        else if (!r.empty()) ++bTransmits;
    }
    void deliver(const Bytes& f, bool toResponder) {
        if (f.empty()) return;
        overhear(*this, f, toResponder);
        if (toResponder) {
            toB(f, a.id.pub);
        } else {
            const auto rx = a.s->receive(b.id.pub, f, now);
            deliver(rx.reply, true);
            if (rx.established) deliver(*a.s->seal(b.id.pub, {1}, false, now), true);
        }
    }
    // Milliseconds until both ends can send, or -1.
    int64_t connect(uint64_t limitMs) {
        const uint64_t start = now;
        for (; now - start <= limitMs; now += 50) {
            attack(*this);
            for (const auto& o : a.s->tick(now)) deliver(o.bytes, true);
            for (const auto& o : tickB ? b.s->tick(clockOfB(now)) : std::vector<PeerSessions::Out>{}) {
                if (o.to == a.id.id) fromB(o.bytes);
                else ++bTransmits;
            }
            if ((now - start) % 5000 == 1000) deliver(a.s->initiate(b.id.pub, now), true);
            if (a.s->hasSession(b.id.pub) && b.s->hasSession(a.id.pub)) return static_cast<int64_t>(now - start);
        }
        return -1;
    }
};

// --- what a link-key holder can compute as a frame MAC without either static private key -------------
Bytes withMac(Bytes frame, const crypto::Key32& key, const Bytes& prefix) {
    Bytes in = prefix;
    in.insert(in.end(), frame.begin(), frame.end());
    const crypto::Mac16 m = crypto::blake2bMac(key, in);
    frame.insert(frame.end(), m.begin(), m.end());
    return frame;
}
crypto::Key32 keyOf(const std::string& label, const std::vector<crypto::Key32>& parts) {
    Bytes in(label.begin(), label.end());
    for (const auto& p : parts) in.insert(in.end(), p.begin(), p.end());
    const crypto::Hash64 h = crypto::blake2b(in);
    crypto::Key32 k{};
    std::copy_n(h.begin(), k.size(), k.begin());
    return k;
}
std::vector<Bytes> insiderForgeries(const Bytes& body, const mesh::PublicKey& to, const mesh::PublicKey& from) {
    const mesh::Identity mallory = fixtures::identity(666);
    const Bytes prefix(to.begin(), to.end());
    std::vector<Bytes> out;
    // The link key alone.
    out.push_back(withMac(body, keyOf("TOTEM mesh v3 frame mac", {psk(), to, from}), {}));
    // The documented pair key, with the wrong shared secret.
    for (const crypto::Key32& ss : {crypto::Key32{}, psk(), crypto::x25519Shared(mallory.priv, to),
                                    crypto::x25519Shared(mallory.priv, from)})
        out.push_back(withMac(body, keyOf("TOTEM mesh v3 pair mac", {psk(), ss, std::min(to, from), std::max(to, from)}), prefix));
    return out;
}
}  // namespace

// --- F1: an outsider with recordings -------------------------------------------------------------

TEST(SessionLiveness, AnHonestPeerConnectsWhileOneRecordedHelloIsReplayed) {
    for (uint64_t every : {50u, 1000u, 3950u, 4000u, 4050u, 5000u}) {
        World w;
        const Bytes rec = recordings(w.a.id, w.b.id.pub, 1, 77)[0];
        ASSERT_FALSE(rec.empty());
        uint64_t last = 0;
        w.attack = [&](World& x) {
            if (x.now - last < every) return;
            last = x.now;
            x.toB(rec, x.a.id.pub);
        };
        for (int i = 0; i < 200; ++i, w.now += 50) w.attack(w);  // the replay is already under way
        const int64_t t = w.connect(60'000);
        EXPECT_GE(t, 0) << "replay every " << every;
        EXPECT_LE(t, 10'000) << "replay every " << every;
    }
}

TEST(SessionLiveness, AnAnswerDoesNotDependOnTick) {
    World w;
    w.tickB = false;
    const Bytes rec = recordings(w.a.id, w.b.id.pub, 1, 77)[0];
    w.attack = [&](World& x) {
        if ((x.now - kT0) % 4000 == 0) x.toB(rec, x.a.id.pub);
    };
    const int64_t t = w.connect(60'000);
    EXPECT_GE(t, 0);
    EXPECT_LE(t, 10'000);
}

TEST(SessionLiveness, AContactServedRecentlyWaitsForOneThatWasNot) {
    // The budget is empty; P was answered long ago, Q a moment before. P's turn comes first even though Q's
    // Hello is the one that arrives when a Challenge becomes available.
    Node hub(1, 1);
    std::vector<std::unique_ptr<Node>> n;
    for (uint64_t i = 0; i < PeerSessions::kChallengeBurst; ++i) n.push_back(std::make_unique<Node>(50 + i, 60 + i));
    uint64_t now = kT0;
    auto hello = [&](Node& p) { return hub.s->receive(p.id.pub, p.s->initiate(hub.id.pub, now), now).reply; };
    for (auto& p : n) {
        EXPECT_FALSE(hello(*p).empty());
        p->boot();
        now += 10;
    }
    Node late(99, 100);
    now += 800;
    EXPECT_TRUE(hello(late).empty());  // never answered, and the budget is empty
    now += PeerSessions::kReplyGapMs;
    hub.s->tick(kT0);  // no time passes; nothing is due to be refilled
    EXPECT_TRUE(hello(*n[0]).empty());  // refilled, but `late` goes first
    const auto out = hub.s->tick(now);
    ASSERT_GE(out.size(), 2u);
    EXPECT_EQ(out[0].to, late.id.id);
    EXPECT_EQ(out[1].to, n[0]->id.id);
}

TEST(SessionLiveness, ManyRecordingsAtAnyRateOnlyDelayTheHonestPeer) {
    // A full LoRa channel at SF7, 125 kHz carries about 65 different 26-byte Hellos per 4 s (about 62 ms
    // each); 71 is past that. Beyond it the attacker is simply jamming. The repeat count must not matter, only how many are distinct.
    for (const size_t repeat : {1u, 5u}) {
        for (uint64_t seed = 0; seed < 6; ++seed) {
            World w(900 + seed);
            const auto recs = recordings(w.a.id, w.b.id.pub, 71, 1000 + 100 * seed);
            size_t next = 0;
            w.attack = [&](World& x) {
                for (size_t i = 0; i < repeat; ++i) x.toB(recs[next++ % recs.size()], x.a.id.pub);
            };
            const uint64_t begin = w.now;
            for (int i = 0; i < 200; ++i, w.now += 50) w.attack(w);
            const int64_t t = w.connect(600'000);
            EXPECT_GE(t, 0) << seed;
            // Transmit stays one Challenge per gap however many Hellos arrive.
            EXPECT_LE(w.bTransmits, (w.now - begin) / PeerSessions::kReplyGapMs + 4);
        }
    }
}

namespace {
using Nonce = std::array<uint8_t, 8>;
Nonce nonceAt(const Bytes& f, size_t at) {
    Nonce n{};
    std::copy_n(f.begin() + static_cast<std::ptrdiff_t>(at), n.size(), n.begin());
    return n;
}
Nonce nonceOf(const Bytes& hello) { return nonceAt(hello, 2); }
std::vector<Nonce> echoes(const Bytes& challenge) {
    std::vector<Nonce> out;
    if (challenge.size() < mesh::kChallengeSize) return out;
    out.push_back(nonceAt(challenge, 2));
    for (size_t i = 18; i + 16 < challenge.size(); i += 8) out.push_back(nonceAt(challenge, i));
    return out;
}
bool holds(const std::vector<Nonce>& v, const Nonce& n) { return std::find(v.begin(), v.end(), n) != v.end(); }

// A responder and one contact's Hellos, delivered by hand.
struct Answers {
    Node hub;
    mesh::Identity from = fixtures::identity(11);
    uint64_t now = kT0;
    explicit Answers(uint64_t seed = 2) : hub(22, seed) {}
    Bytes hear(const Bytes& hello) { return hub.s->receive(from.pub, hello, now).reply; }
    // What is sent one gap after the Hellos waiting now were heard.
    Bytes next() {
        now += PeerSessions::kReplyGapMs;
        const auto out = hub.s->tick(now);
        EXPECT_LE(out.size(), 1u);
        return out.empty() ? Bytes{} : out[0].bytes;
    }
};
}  // namespace

TEST(SessionLiveness, TheLastAnsweredHellosAreRememberedAndNoMore) {
    Answers x;
    const auto recs = recordings(x.from, x.hub.id.pub, PeerSessions::kAnsweredMax + 1, 20'000);
    for (const Bytes& r : recs) {
        EXPECT_FALSE(x.hear(r).empty());
        x.now += PeerSessions::kReplyGapMs;
    }
    for (size_t i = 1; i < recs.size(); ++i) EXPECT_TRUE(x.hear(recs[i]).empty()) << i;
    EXPECT_TRUE(x.next().empty());  // nor did any of them wait
    EXPECT_FALSE(x.hear(recs[0]).empty());
}

TEST(SessionLiveness, AWaitingHelloCountsOnceHoweverOftenItIsHeard) {
    Answers x;
    const auto recs = recordings(x.from, x.hub.id.pub, 4, 21'000);
    ASSERT_EQ(x.hear(recs[0]).size(), mesh::kChallengeSize);
    for (int i = 0; i < 20; ++i)
        for (const Bytes& r : recs) EXPECT_TRUE(x.hear(r).empty());
    const Bytes c = x.next();
    ASSERT_EQ(c.size(), mesh::kChallengeSize + 2 * 8);
    for (size_t i = 1; i < recs.size(); ++i) EXPECT_TRUE(holds(echoes(c), nonceOf(recs[i])));
    EXPECT_TRUE(x.next().empty());
}

TEST(SessionLiveness, NeitherOrderNorChoiceOfRecordingsDecidesWhoIsAnswered) {
    // Eight recordings heard first and picked for their small nonces, then one genuine Hello: 8 in 9.
    int answered = 0;
    constexpr int kTrials = 60;
    for (uint64_t seed = 0; seed < kTrials; ++seed) {
        Answers x(30'000 + seed);
        auto recs = recordings(x.from, x.hub.id.pub, 40, 40'000 + 100 * seed);
        std::sort(recs.begin(), recs.end(), [](const Bytes& a, const Bytes& b) { return nonceOf(a) < nonceOf(b); });
        ASSERT_FALSE(x.hear(recs[0]).empty());
        for (size_t i = 1; i <= mesh::kMaxEchoes; ++i) x.hear(recs[i]);
        x.hear(recs.back());
        const auto got = echoes(x.next());
        EXPECT_EQ(got.size(), mesh::kMaxEchoes);
        answered += holds(got, nonceOf(recs.back())) ? 1 : 0;
    }
    EXPECT_GE(answered, 40);
    EXPECT_LT(answered, kTrials);  // the ninth is really left out sometimes

    // Who is left out is drawn again each time, so watching the answers teaches nothing.
    Answers x;
    const auto nine = recordings(x.from, x.hub.id.pub, mesh::kMaxEchoes + 1, 50'000);
    std::vector<size_t> leftOut;
    for (uint64_t round = 0; round < 16; ++round) {
        // Push the nine out of memory, and take the turn.
        for (const Bytes& f : recordings(x.from, x.hub.id.pub, PeerSessions::kAnsweredMax, 60'000 + 100 * round)) {
            x.now += PeerSessions::kReplyGapMs;
            EXPECT_FALSE(x.hear(f).empty());
        }
        for (const Bytes& r : nine) EXPECT_TRUE(x.hear(r).empty());
        const auto got = echoes(x.next());
        ASSERT_EQ(got.size(), mesh::kMaxEchoes);
        for (size_t i = 0; i < nine.size(); ++i)
            if (!holds(got, nonceOf(nine[i]))) leftOut.push_back(i);
    }
    std::sort(leftOut.begin(), leftOut.end());
    leftOut.erase(std::unique(leftOut.begin(), leftOut.end()), leftOut.end());
    EXPECT_GE(leftOut.size(), 4u);
}

TEST(SessionLiveness, PairKeysCostOneDiffieHellmanPerContactAndABoundedRateBeyondTheCap) {
    Node hub(1, 1);
    Bytes junk(mesh::kHelloSize, 0);
    junk[0] = mesh::kSessionVersion;
    auto forge = [&](uint64_t i, uint64_t now) { hub.s->receive(fixtures::identity(5000 + i).pub, junk, now); };
    for (int pass = 0; pass < 3; ++pass)
        for (uint64_t i = 0; i < PeerSessions::kMaxPairs; ++i) forge(i, kT0);
    EXPECT_EQ(hub.s->pairDerivations(), PeerSessions::kMaxPairs);
    EXPECT_EQ(hub.s->pairCount(), PeerSessions::kMaxPairs);
    for (uint64_t i = 0; i < 100; ++i) forge(PeerSessions::kMaxPairs + i, kT0);
    EXPECT_EQ(hub.s->pairDerivations(), PeerSessions::kMaxPairs);
    EXPECT_EQ(hub.s->pairCount(), PeerSessions::kMaxPairs);
    // One more contact than fits still gets through, a moment later.
    Node late(99, 100);
    const uint64_t t = kT0 + PeerSessions::kDhRefillMs;
    EXPECT_FALSE(hub.s->receive(late.id.pub, late.s->initiate(hub.id.pub, t), t).reply.empty());
    EXPECT_EQ(hub.s->pairCount(), PeerSessions::kMaxPairs);
    EXPECT_EQ(hub.s->pairDerivations(), PeerSessions::kMaxPairs + 1);

    hub.s->forget(late.id.id);
    EXPECT_EQ(hub.s->pairCount(), PeerSessions::kMaxPairs - 1);
    hub.s->retain([](const mesh::PublicKey&) { return false; });
    EXPECT_EQ(hub.s->pairCount(), 0u);
}

TEST(SessionLiveness, ALowOrderKeyHasNoPairKey) {
    Node hub(1, 1);
    mesh::PublicKey low{};
    low[0] = 1;  // order 4
    EXPECT_TRUE(hub.s->initiate(low, kT0).empty());
    EXPECT_EQ(hub.s->pairCount(), 0u);
    EXPECT_EQ(hub.s->peerCount(), 0u);
}

TEST(SessionLiveness, JunkUnderALowOrderKeyCostsOneDerivationAndBlocksNobody) {
    Node hub(1, 1), honest(77, 78);
    mesh::PublicKey low{};
    low[0] = 1;
    for (size_t size : {mesh::kHelloSize, mesh::kChallengeSize, mesh::kHandshake1Size, mesh::kHandshake2Size}) {
        Bytes junk(size, 0);
        junk[0] = mesh::kSessionVersion;
        junk[1] = size == mesh::kHelloSize ? 0 : size == mesh::kChallengeSize ? 1 : size == mesh::kHandshake1Size ? 2 : 3;
        // A MAC under an all-zero key, in case a failure is kept as one.
        Bytes covered(hub.id.pub.begin(), hub.id.pub.end());
        covered.insert(covered.end(), junk.begin(), junk.end() - 16);
        const crypto::Mac16 m = crypto::blake2bMac(crypto::Key32{}, covered);
        std::copy(m.begin(), m.end(), junk.end() - 16);
        for (size_t i = 0; i < PeerSessions::kMaxPairs; ++i)
            EXPECT_TRUE(hub.s->receive(low, junk, kT0).reply.empty());
    }
    EXPECT_EQ(hub.s->pairDerivations(), 1u);
    EXPECT_EQ(hub.s->pairCount(), 0u);
    EXPECT_FALSE(hub.s->receive(honest.id.pub, honest.s->initiate(hub.id.pub, kT0), kT0).reply.empty());
    EXPECT_FALSE(hub.s->initiate(fixtures::identity(88).pub, kT0).empty());
    EXPECT_EQ(hub.s->pairCount(), 2u);
    EXPECT_EQ(hub.s->pairDerivations(), 3u);
    // Forgetting the contact forgets the failure.
    Bytes junk(mesh::kHelloSize, 0);
    junk[0] = mesh::kSessionVersion;
    hub.s->receive(low, junk, kT0);
    EXPECT_EQ(hub.s->pairDerivations(), 3u);
    hub.s->forget(mesh::peerIdOf(low));
    hub.s->receive(low, junk, kT0);
    EXPECT_EQ(hub.s->pairDerivations(), 4u);
}

TEST(SessionLiveness, AFailedKeyIsNotTheFirstToMakeRoom) {
    Node hub(1, 1);
    mesh::PublicKey low{};
    low[0] = 1;
    Bytes junk(mesh::kHelloSize, 0);
    junk[0] = mesh::kSessionVersion;
    auto forge = [&](uint64_t i, uint64_t now) { hub.s->receive(fixtures::identity(5000 + i).pub, junk, now); };
    for (uint64_t i = 1; i < PeerSessions::kMaxPairs; ++i) forge(i, kT0);
    const uint64_t t = kT0 + 10 * PeerSessions::kDhRefillMs;
    hub.s->receive(low, junk, t);
    forge(PeerSessions::kMaxPairs, t);  // pushes out one of the older ones
    const uint32_t before = hub.s->pairDerivations();
    hub.s->receive(low, junk, t);
    EXPECT_EQ(hub.s->pairDerivations(), before);
}

TEST(SessionLiveness, TheLeastRecentlyHeardPairMakesRoom) {
    Node hub(1, 1);
    Bytes junk(mesh::kHelloSize, 0);
    junk[0] = mesh::kSessionVersion;
    auto forge = [&](uint64_t i, uint64_t now) { hub.s->receive(fixtures::identity(5000 + i).pub, junk, now); };
    for (uint64_t i = 0; i < PeerSessions::kMaxPairs; ++i) forge(i, kT0);
    const uint64_t t = kT0 + 10 * PeerSessions::kDhRefillMs;
    for (uint64_t i = 0; i < PeerSessions::kMaxPairs; ++i)
        if (i != 7) forge(i, t);
    forge(PeerSessions::kMaxPairs, t);  // pushes out 7
    EXPECT_EQ(hub.s->pairDerivations(), PeerSessions::kMaxPairs + 1);
    for (uint64_t i = 0; i < PeerSessions::kMaxPairs; ++i)
        if (i != 7) forge(i, t);
    EXPECT_EQ(hub.s->pairDerivations(), PeerSessions::kMaxPairs + 1);
    forge(7, t);
    EXPECT_EQ(hub.s->pairDerivations(), PeerSessions::kMaxPairs + 2);
}

TEST(SessionLiveness, RecordingsOfManyContactsDoNotLockOutOne) {
    World w;
    std::vector<mesh::Identity> others;
    std::vector<Bytes> recs;
    for (uint64_t i = 0; i < 20; ++i) {
        others.push_back(fixtures::identity(3000 + i));
        recs.push_back(recordings(others.back(), w.b.id.pub, 1, 4000 + i)[0]);
    }
    const Bytes own = recordings(w.a.id, w.b.id.pub, 1, 77)[0];
    w.attack = [&](World& x) {
        for (size_t i = 0; i < recs.size(); ++i) x.toB(recs[i], others[i].pub);
        x.toB(own, x.a.id.pub);
    };
    const uint64_t begin = w.now;
    for (int i = 0; i < 400; ++i, w.now += 50) w.attack(w);
    const int64_t t = w.connect(120'000);
    EXPECT_GE(t, 0);
    EXPECT_LE(t, 60'000);
    // The global transmit budget held while 21 recordings were replayed 20 times a second.
    EXPECT_LE(w.bTransmits, 8 + (w.now - begin) / 1000 + 4);
    EXPECT_EQ(w.b.s->dhMessages(), 1u);
}

TEST(SessionLiveness, ReplayedChallengesAndHandshakesDoNotStopTheHonestPeer) {
    // Everything an earlier complete handshake put on the air, both ways, over and over.
    World w;
    std::vector<std::pair<bool, Bytes>> tape;
    w.overhear = [&](World&, const Bytes& f, bool toResponder) { tape.emplace_back(toResponder, f); };
    ASSERT_GE(w.connect(20'000), 0);
    w.overhear = [](World&, const Bytes&, bool) {};
    ASSERT_GE(tape.size(), 5u);
    w.a.boot();
    w.b.boot();
    w.now += 1000;
    w.attack = [&](World& x) {
        for (const auto& [toResponder, f] : tape) {
            if (toResponder) x.toB(f, x.a.id.pub);
            else EXPECT_TRUE(x.a.s->receive(x.b.id.pub, f, x.now).reply.empty());
        }
    };
    const int64_t t = w.connect(60'000);
    EXPECT_GE(t, 0);
    EXPECT_LE(t, 10'000);
    EXPECT_EQ(w.b.s->dhMessages(), 1u);
}

// --- F4: a link-key holder -----------------------------------------------------------------------

TEST(SessionLiveness, ALinkKeyHolderCannotLockAnAttemptWithAForgedChallenge) {
    World w;
    size_t forged = 0;
    w.overhear = [&](World& x, const Bytes& f, bool toResponder) {
        if (!toResponder || f[1] != static_cast<uint8_t>(mesh::SessionFrame::Hello)) return;
        // A junk token, delivered before the real answer.
        Bytes body{mesh::kSessionVersion, 1};
        body.insert(body.end(), f.begin() + 2, f.begin() + 10);
        body.insert(body.end(), 8, 0xEE);
        for (const Bytes& c : insiderForgeries(body, x.a.id.pub, x.b.id.pub)) {
            ++forged;
            const Bytes answer = x.a.s->receive(x.b.id.pub, c, x.now).reply;
            EXPECT_TRUE(answer.empty());
            if (!answer.empty()) x.b.s->receive(x.a.id.pub, answer, x.now);
        }
    };
    const int64_t t = w.connect(60'000);
    EXPECT_GT(forged, 0u);
    EXPECT_GE(t, 0);
    EXPECT_LE(t, 2000);
}

TEST(SessionLiveness, ALinkKeyHolderSpendsNoDiffieHellmanAndLocksOutNobody) {
    World w;
    const mesh::Identity x = fixtures::identity(33);  // another bound contact of b, whom Mallory imitates
    fixtures::SeededEntropy r(5);
    std::array<uint8_t, 8> token{};
    size_t sent = 0;
    w.attack = [&](World& u) {
        for (const auto& from : {x.pub, u.a.id.pub}) {
            Bytes h{mesh::kSessionVersion, 0};
            h.insert(h.end(), mesh::kHelloSize - 2 - 16, 1);
            for (const Bytes& f : insiderForgeries(h, u.b.id.pub, from)) {
                const Bytes c = u.b.s->receive(from, f, u.now).reply;
                EXPECT_TRUE(c.empty());
                if (c.size() >= 18) std::copy_n(c.begin() + 10, 8, token.begin());
            }
            Bytes h1{mesh::kSessionVersion, 2}, junk(100);
            ASSERT_TRUE(r.fill(junk.data(), junk.size()));
            h1.insert(h1.end(), token.begin(), token.end());
            h1.insert(h1.end(), junk.begin(), junk.end());
            for (const Bytes& f : insiderForgeries(h1, u.b.id.pub, from)) {
                ++sent;
                u.b.s->receive(from, f, u.now);
            }
        }
    };
    for (int i = 0; i < 200; ++i, w.now += 50) w.attack(w);
    EXPECT_EQ(w.b.s->dhMessages(), 0u);
    const int64_t t = w.connect(60'000);
    EXPECT_GT(sent, 1000u);
    EXPECT_GE(t, 0);
    EXPECT_LE(t, 2000);
    EXPECT_EQ(w.b.s->dhMessages(), 1u);
}

TEST(SessionLiveness, AMisbehavingBoundContactSpendsOnlyItsOwnBudget) {
    // X is a real, Verified contact and opens handshakes as fast as it can, never confirming one.
    World w;
    Node x(33, 3);
    uint32_t seed = 5000;
    w.attack = [&](World& u) {
        Node evil(x.id, seed++);
        const Bytes c = u.b.s->receive(x.id.pub, evil.s->initiate(u.b.id.pub, u.now), u.now).reply;
        if (!c.empty()) u.b.s->receive(x.id.pub, evil.s->receive(u.b.id.pub, c, u.now).reply, u.now);
    };
    const uint64_t begin = w.now;
    for (int i = 0; i < 400; ++i, w.now += 50) w.attack(w);
    const uint32_t spent = w.b.s->dhMessages();
    EXPECT_GE(spent, 1u);
    EXPECT_LE(spent, PeerSessions::kDhBurst + (w.now - begin) / PeerSessions::kDhRefillMs + 1);
    const int64_t t = w.connect(60'000);
    EXPECT_GE(t, 0);
    EXPECT_LE(t, 10'000);
}

TEST(SessionLiveness, OneTokenAndManyEphemeralsFromABoundContactIsHeldByItsOwnBudget) {
    World w;
    Node x(33, 6000);
    Bytes challenge;
    uint32_t tried = 0;
    for (size_t i = 0; i < 40; ++i) {
        Node m(x.id, 6000);  // the same seed gives the same Hello, so one Challenge serves them all
        const Bytes hello = m.s->initiate(w.b.id.pub, w.now);
        if (i == 0) challenge = w.b.s->receive(x.id.pub, hello, w.now).reply;
        Bytes skip(64 * (i + 1));  // ...and a different ephemeral
        ASSERT_TRUE(m.rng.fill(skip.data(), skip.size()));
        const Bytes hs1 = m.s->receive(w.b.id.pub, challenge, w.now).reply;
        ASSERT_FALSE(hs1.empty());
        w.b.s->receive(x.id.pub, hs1, w.now);
        ++tried;
    }
    EXPECT_EQ(tried, 40u);
    EXPECT_EQ(w.b.s->dhMessages(), PeerSessions::kDhBurst);
    const int64_t t = w.connect(60'000);
    EXPECT_GE(t, 0);
    EXPECT_LE(t, 2000);
}

TEST(SessionLiveness, EveryUnconfirmedSlotTakenByOthersIsNotALockout) {
    World w;
    std::vector<std::unique_ptr<Node>> others;
    Bytes lastAnswer;
    for (uint64_t i = 0; i < PeerSessions::kMaxResponding; ++i) {
        others.push_back(std::make_unique<Node>(700 + i, 800 + i));
        Node& o = *others.back();
        w.now += 1000;
        const Bytes c = w.b.s->receive(o.id.pub, o.s->initiate(w.b.id.pub, w.now), w.now).reply;
        const Bytes h1 = o.s->receive(w.b.id.pub, c, w.now).reply;
        lastAnswer = w.b.s->receive(o.id.pub, h1, w.now).reply;
        ASSERT_FALSE(lastAnswer.empty());
    }
    ASSERT_EQ(w.b.s->respondingCount(), PeerSessions::kMaxResponding);
    const int64_t t = w.connect(60'000);
    EXPECT_GE(t, 0);
    EXPECT_LE(t, 2000);
    EXPECT_LE(w.b.s->respondingCount(), PeerSessions::kMaxResponding);
    // The oldest gave way, not the newest.
    Node& newest = *others.back();
    ASSERT_TRUE(newest.s->receive(w.b.id.pub, lastAnswer, w.now).established);
    EXPECT_TRUE(w.b.s->receive(newest.id.pub, *newest.s->seal(w.b.id.pub, {1}, false, w.now), w.now).established);
}

TEST(SessionLiveness, AHelloThatWaitedIsNotAnsweredByTheLowerKeyWhileItOpens) {
    mesh::Identity lower = fixtures::identity(11), higher = fixtures::identity(22);
    if (higher.pub < lower.pub) std::swap(lower, higher);
    Node low(lower, 1);
    const auto recs = recordings(higher, lower.pub, 2, 23'000);
    ASSERT_FALSE(low.s->receive(higher.pub, recs[0], kT0).reply.empty());
    ASSERT_TRUE(low.s->receive(higher.pub, recs[1], kT0).reply.empty());  // waits
    ASSERT_FALSE(low.s->initiate(higher.pub, kT0).empty());
    EXPECT_TRUE(low.s->tick(kT0 + PeerSessions::kReplyGapMs).empty());
}

// --- F9: clock steps -----------------------------------------------------------------------------

TEST(SessionLiveness, AClockThatStepsBackAnHourDoesNotStopTheNode) {
    World w;
    ASSERT_GE(w.connect(20'000), 0);
    w.a.boot();
    w.now += 1000;
    const uint64_t step = 3'600'000;
    w.clockOfB = [&](uint64_t t) { return t - step; };
    const int64_t t = w.connect(120'000);
    EXPECT_GE(t, 0);
    EXPECT_LE(t, 10'000);
    // The initiator's clock may step as well, in the middle of its own attempt.
    World v;
    ASSERT_FALSE(v.a.s->initiate(v.b.id.pub, v.now).empty());  // lost
    v.now -= step;
    const int64_t s = v.connect(120'000);
    EXPECT_GE(s, 0);
    EXPECT_LE(s, 30'000);
}

TEST(SessionLiveness, TwoCallersWhoseClocksDisagreeALittleDoNotSpeedTimeUp) {
    World w;
    ASSERT_GE(w.connect(20'000), 0);
    for (uint64_t i = 0; i < 2 * PeerSessions::kRekeyAfterMs; i += 500) {
        w.b.s->tick(w.now);
        w.b.s->tick(w.now - 500);
    }
    EXPECT_FALSE(w.b.s->needsHandshake(w.a.id.pub, w.now));
    EXPECT_TRUE(w.b.s->hasSession(w.a.id.pub));
}

TEST(SessionLiveness, AStepBackDoesNotReviveWhatHadExpired) {
    World w;
    std::vector<Bytes> tape;
    w.overhear = [&](World&, const Bytes& f, bool toResponder) {
        if (toResponder) tape.push_back(f);
    };
    ASSERT_GE(w.connect(20'000), 0);
    w.overhear = [](World&, const Bytes&, bool) {};
    const uint64_t recorded = w.now;
    w.now += 3 * PeerSessions::kTokenSlotMs;
    w.b.s->tick(w.now);
    w.b.s->forget(w.a.id.id);
    w.now = recorded;  // exactly when the token was good
    for (const Bytes& f : tape) {
        if (f[1] == static_cast<uint8_t>(mesh::SessionFrame::Hello)) continue;
        EXPECT_TRUE(w.b.s->receive(w.a.id.pub, f, w.now).reply.empty());
    }
    EXPECT_EQ(w.b.s->dhMessages(), 1u);
    // Nor does it refill anything: replies while the clock crawls backwards stay inside the gap.
    size_t replies = 0;
    const Bytes rec = recordings(w.a.id, w.b.id.pub, 1, 77)[0];
    for (int i = 0; i < 500; ++i) {
        w.now -= 1000;
        replies += w.b.s->receive(w.a.id.pub, rec, w.now).reply.empty() ? 0 : 1;
    }
    EXPECT_LE(replies, 1u);
}
