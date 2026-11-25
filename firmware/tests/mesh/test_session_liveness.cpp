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
    Node a{11, 1}, b{22, 2};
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
    // 71 different 22-byte Hellos per 4 s is a full LoRa channel at SF7, 125 kHz (about 56 ms each). Beyond
    // that the attacker is simply jamming. The repeat count must not matter, only how many are distinct.
    for (const size_t repeat : {1u, 5u}) {
        for (uint64_t seed = 0; seed < 6; ++seed) {
            World w;
            w.b = Node(22, 900 + seed);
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
    for (uint64_t i = 0; i < PeerSessions::kMaxResponding; ++i) {
        others.push_back(std::make_unique<Node>(700 + i, 800 + i));
        Node& o = *others.back();
        w.now += 1000;
        const Bytes c = w.b.s->receive(o.id.pub, o.s->initiate(w.b.id.pub, w.now), w.now).reply;
        const Bytes h1 = o.s->receive(w.b.id.pub, c, w.now).reply;
        ASSERT_FALSE(w.b.s->receive(o.id.pub, h1, w.now).reply.empty());
    }
    ASSERT_EQ(w.b.s->respondingCount(), PeerSessions::kMaxResponding);
    const int64_t t = w.connect(60'000);
    EXPECT_GE(t, 0);
    EXPECT_LE(t, 2000);
    EXPECT_LE(w.b.s->respondingCount(), PeerSessions::kMaxResponding);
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
