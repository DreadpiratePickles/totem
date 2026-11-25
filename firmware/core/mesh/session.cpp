#include "core/mesh/session.hpp"

#include <algorithm>
#include <string_view>

namespace totem::mesh {

namespace {

using Bytes = std::vector<uint8_t>;
namespace noise = crypto::noise;

constexpr size_t kMac = 16;

void append(Bytes& out, const uint8_t* p, size_t n) { out.insert(out.end(), p, p + n); }
template <class C>
void append(Bytes& out, const C& c) {
    out.insert(out.end(), c.begin(), c.end());
}
void putU32(Bytes& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
uint32_t getU32(const uint8_t* p) {
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(p[i]) << (8 * i);
    return v;
}
Bytes header(SessionFrame t) { return {kSessionVersion, static_cast<uint8_t>(t)}; }

// Both are readings of time_(), which never goes back.
uint64_t since(uint64_t now, uint64_t stamp) { return now - stamp; }

Bytes macInput(const PublicKey& to, Bytes::const_iterator begin, Bytes::const_iterator end) {
    Bytes in(to.begin(), to.end());
    in.insert(in.end(), begin, end);
    return in;
}

}  // namespace

PeerSessions::PeerSessions(const Identity& self, const crypto::Key32& psk, crypto::IEntropy& entropy)
    : psk_(psk), entropy_(entropy) {
    self_.pub = self.pub;
    self_.priv = noise::Secret(self.priv);
    self_.id = self.id;
}

// A step back of more than kClockSlackMs is the clock being set: carry on from here. A smaller one is two
// callers reading the clock in a different order: wait for it, so that it is not counted twice.
uint64_t PeerSessions::time_(uint64_t clock) {
    if (clock >= lastClock_) {
        timeMs_ += clock - lastClock_;
        lastClock_ = clock;
    } else if (lastClock_ - clock > kClockSlackMs) {
        lastClock_ = clock;
    }
    return timeMs_;
}

bool PeerSessions::Bucket::take(uint32_t cap, uint64_t refillMs, uint64_t now) {
    const uint64_t refill = since(now, ms) / refillMs;
    level = static_cast<uint32_t>(std::min<uint64_t>(cap, level + refill));
    ms += refill * refillMs;
    if (level == 0) return false;
    --level;
    return true;
}

// --- tables -----------------------------------------------------------------------------------

PeerSessions::Slot* PeerSessions::find_(const PublicKey& peer) {
    for (Slot& s : slots_)
        if (s.pub == peer) return &s;
    return nullptr;
}
const PeerSessions::Slot* PeerSessions::find_(const PublicKey& peer) const {
    for (const Slot& s : slots_)
        if (s.pub == peer) return &s;
    return nullptr;
}

void PeerSessions::eraseSlot_(size_t i) { slots_.erase(slots_.begin() + static_cast<std::ptrdiff_t>(i)); }

// Only called for a peer we open to ourselves, or one that has just proved its static key.
PeerSessions::Slot& PeerSessions::obtain_(const PublicKey& peer, uint64_t now) {
    if (Slot* s = find_(peer)) return *s;
    if (slots_.size() >= kMaxPeers) {
        size_t oldest = 0;
        for (size_t i = 1; i < slots_.size(); ++i)
            if (slots_[i].lastUsedMs < slots_[oldest].lastUsedMs) oldest = i;
        eraseSlot_(oldest);
    }
    Slot& s = slots_.emplace_back();
    s.pub = peer;
    s.id = peerIdOf(peer);
    s.lastUsedMs = now;
    return s;
}

void PeerSessions::forget(const PeerId& id) {
    for (size_t i = slots_.size(); i-- > 0;)
        if (slots_[i].id == id) eraseSlot_(i);
    std::erase_if(pairs_, [&](const Pair& p) { return p.id == id; });
}

size_t PeerSessions::initiatingCount() const {
    return static_cast<size_t>(
        std::count_if(slots_.begin(), slots_.end(), [](const Slot& s) { return s.init.has_value(); }));
}
size_t PeerSessions::respondingCount() const {
    return static_cast<size_t>(
        std::count_if(slots_.begin(), slots_.end(), [](const Slot& s) { return s.next.has_value(); }));
}
size_t PeerSessions::pairCount() const {
    return static_cast<size_t>(std::count_if(pairs_.begin(), pairs_.end(), [](const Pair& p) { return p.usable; }));
}
bool PeerSessions::hasSession(const PublicKey& peer) const {
    const Slot* s = find_(peer);
    return s && s->current;
}

bool PeerSessions::newIndex_(uint32_t& out, const Slot* slot) {
    for (int tries = 0; tries < 4; ++tries) {
        uint8_t b[4];
        if (!entropy_.fill(b, sizeof b)) return false;
        out = getU32(b);
        const bool taken = slot && ((slot->current && slot->current->localIndex == out) ||
                                    (slot->previous && slot->previous->localIndex == out) ||
                                    (slot->next && slot->next->localIndex == out) ||
                                    (slot->init && slot->init->localIndex == out));
        if (!taken) return true;
    }
    return false;
}

// --- filter: pair MAC and token -----------------------------------------------------------------

PeerSessions::Pair* PeerSessions::pair_(const PublicKey& peer, uint64_t now) {
    for (Pair& p : pairs_)
        if (p.pub == peer) {
            p.usedMs = now;
            return p.usable ? &p : nullptr;
        }
    // Past kMaxPairs contacts the least recently heard one makes room, at a bounded rate.
    if (!derivations_.take(static_cast<uint32_t>(kMaxPairs), kDhRefillMs, now)) return nullptr;
    ++pairDerivations_;
    noise::Secret shared;
    const bool usable = crypto::x25519SharedChecked(shared.b, self_.priv.b, peer);
    if (pairs_.size() >= kMaxPairs)
        pairs_.erase(std::min_element(pairs_.begin(), pairs_.end(),
                                      [](const Pair& a, const Pair& b) { return a.usedMs < b.usedMs; }));
    if (!usable) {  // remembered without a MAC key, and refused above from now on
        Pair& p = pairs_.emplace_back();
        p.pub = peer;
        p.id = peerIdOf(peer);
        p.usedMs = now;
        return nullptr;
    }
    static constexpr std::string_view kLabel = "TOTEM mesh v3 pair mac";
    Bytes in;
    in.reserve(kLabel.size() + 4 * 32);  // never reallocated: it holds two keys
    append(in, kLabel);
    append(in, psk_.b);
    append(in, shared.b);
    append(in, std::min(self_.pub, peer));
    append(in, std::max(self_.pub, peer));
    crypto::Hash64 h = crypto::blake2b(in);
    crypto::wipe(in);
    Pair& p = pairs_.emplace_back();
    p.usable = true;
    std::copy_n(h.begin(), p.mac.b.size(), p.mac.b.begin());
    crypto::wipe(h);
    p.pub = peer;
    p.id = peerIdOf(peer);
    p.usedMs = now;
    p.dh.ms = now;
    return &p;
}

void PeerSessions::appendMac_(Bytes& frame, const Pair& pair) const {
    append(frame, crypto::blake2bMac(pair.mac.b, macInput(pair.pub, frame.begin(), frame.end())));
}

bool PeerSessions::macOk_(const Bytes& frame, const Pair& pair) const {
    crypto::Mac16 mac{};
    const auto body = frame.end() - static_cast<std::ptrdiff_t>(kMac);
    std::copy(body, frame.end(), mac.begin());
    return crypto::blake2bMacOk(pair.mac.b, macInput(self_.pub, frame.begin(), body), mac);
}

// Under a secret only this power cycle knows.
bool PeerSessions::bootMac_(crypto::Mac16& out, const Bytes& in) {
    if (!bootSecret_) {
        noise::Secret fresh;
        if (!entropy_.fill(fresh.b.data(), fresh.b.size())) return false;
        bootSecret_ = fresh;
    }
    out = crypto::blake2bMac(bootSecret_->b, in);
    return true;
}

bool PeerSessions::token_(Nonce8& out, const PeerId& peer, uint64_t slot) {
    Bytes in{'T'};
    append(in, peer);
    for (int i = 0; i < 8; ++i) in.push_back(static_cast<uint8_t>(slot >> (8 * i)));
    crypto::Mac16 m{};
    if (!bootMac_(m, in)) return false;
    std::copy_n(m.begin(), out.size(), out.begin());
    return true;
}

Bytes PeerSessions::prologue_(const uint8_t token[8], const PeerId& initiator, const PeerId& responder) const {
    static constexpr std::string_view kLabel = "TOTEM mesh v3";
    Bytes p(kLabel.begin(), kLabel.end());
    append(p, token, 8);
    append(p, initiator);
    append(p, responder);
    return p;
}

// --- sending ----------------------------------------------------------------------------------

Bytes PeerSessions::sealWith_(Session& s, const Bytes& plain) {
    Bytes f = header(SessionFrame::Transport);
    putU32(f, s.remoteIndex);
    putU32(f, s.sendCounter);
    const Bytes sealed = noise::sealAt(s.sendKey.b, s.sendCounter, f, plain);
    append(f, sealed);
    ++s.sendCounter;
    if (s.sendCounter % kEpochMessages == 0) noise::rekey(s.sendKey.b);  // the old key is overwritten
    return f;
}

std::optional<Bytes> PeerSessions::seal(const PublicKey& peer, const Bytes& plain, bool expectsReply,
                                        uint64_t clock) {
    const uint64_t now = time_(clock);
    Slot* slot = find_(peer);
    if (!slot || !slot->current) return std::nullopt;
    Session& s = *slot->current;
    if (since(now, s.createdMs) >= kSessionLifetimeMs || s.sendCounter >= kMaxMessages) return std::nullopt;
    if (expectsReply && !s.waiting) {
        s.waiting = true;
        s.waitingSinceMs = now;
    }
    slot->lastUsedMs = now;
    return sealWith_(s, plain);
}

bool PeerSessions::needsHandshake(const PublicKey& peer, uint64_t clock) {
    const uint64_t now = time_(clock);
    const Slot* slot = find_(peer);
    if (!slot || !slot->current) return true;
    const Session& s = *slot->current;
    return since(now, s.createdMs) >= kRekeyAfterMs || s.sendCounter >= kRekeyAfterMessages ||
           (s.waiting && since(now, s.waitingSinceMs) >= kUnansweredMs);
}

bool PeerSessions::startHello_(Initiator& in, const Pair& pair) {
    if (!entropy_.fill(in.nonce.data(), in.nonce.size())) return false;
    in.awaitingHandshake2 = false;
    in.noise.reset();
    in.handshake1Sends = 0;
    in.handshake2Tries = 0;
    in.frame = header(SessionFrame::Hello);
    append(in.frame, in.nonce);
    appendMac_(in.frame, pair);
    return true;
}

Bytes PeerSessions::initiate(const PublicKey& peer, uint64_t clock) {
    const uint64_t now = time_(clock);
    if (const Slot* slot = find_(peer)) {
        if (slot->init) return {};
        // The peer has just opened to us; its first transport frame is due.
        if (slot->next && since(now, slot->next->createdMs) < kRetryMs) return {};
    }
    if (initiatingCount() >= kMaxInitiating) return {};
    Initiator in;
    const Pair* pair = pair_(peer, now);
    if (!pair || !startHello_(in, *pair)) return {};
    in.lastSendMs = now;
    in.sends = 1;
    Slot& slot = obtain_(peer, now);
    slot.lastUsedMs = now;
    slot.init = std::move(in);
    return slot.init->frame;
}

std::vector<PeerSessions::Out> PeerSessions::tick(uint64_t clock) {
    const uint64_t now = time_(clock);
    std::vector<Out> out;
    for (size_t i = slots_.size(); i-- > 0;) {
        Slot& s = slots_[i];
        if (s.current && since(now, s.current->createdMs) >= kSessionLifetimeMs) s.current.reset();
        if (s.previous && since(now, s.previousSinceMs) >= kPreviousSessionMs) s.previous.reset();
        if (s.next && since(now, s.next->createdMs) >= kResponderHalfOpenMs) {
            s.next.reset();
            s.nextHandshake2.clear();
        }
        for (auto* sess : {&s.current, &s.previous, &s.next})
            if (*sess && (*sess)->olderKey && since(now, (*sess)->olderSinceMs) >= kPreviousEpochMs)
                (*sess)->olderKey.reset();
        if (s.init && since(now, s.init->lastSendMs) >= kRetryMs) {
            Initiator& in = *s.init;
            if (in.sends >= kMaxSends) {
                s.init.reset();
            } else {
                ++in.sends;
                in.lastSendMs = now;
                bool ready = true;
                // A new Hello each time: a repeat of an answered one is not answered again. After two
                // Handshake1 unanswered too: the responder may have rebooted or the token expired.
                if (!in.awaitingHandshake2 || in.handshake1Sends >= 2) {
                    const Pair* pair = pair_(s.pub, now);
                    ready = pair && startHello_(in, *pair);
                }
                if (ready) {
                    if (in.awaitingHandshake2) ++in.handshake1Sends;
                    out.push_back({s.id, in.frame});
                }
            }
        }
        if (!s.current && !s.previous && !s.next && !s.init) eraseSlot_(i);
    }

    // Waiting Hellos, the contact answered longest ago first.
    std::vector<Pair*> due;
    for (Pair& p : pairs_) {
        if (p.waiting.empty() || !due_(p, now)) continue;
        const Slot* slot = find_(p.pub);
        if (slot && slot->init && winsAgainst_(p.pub)) p.waiting.clear();  // the peer answers ours
        else due.push_back(&p);
    }
    std::sort(due.begin(), due.end(), [](const Pair* a, const Pair* b) { return a->replied < b->replied; });
    for (Pair* p : due) {
        if (!challenges_.take(kChallengeBurst, kChallengeRefillMs, now)) break;
        Bytes f = challenge_(*p, now);
        if (!f.empty()) out.push_back({p->id, std::move(f)});
    }
    return out;
}

// --- receiving --------------------------------------------------------------------------------

PeerSessions::Rx PeerSessions::receive(const PublicKey& peer, const Bytes& f, uint64_t clock) {
    const uint64_t now = time_(clock);
    if (f.size() < 2 || f[0] != kSessionVersion) return {};
    // Exact length first, then the MAC, before any state is looked at.
    bool sized = false;
    switch (static_cast<SessionFrame>(f[1])) {
        case SessionFrame::Hello: sized = f.size() == kHelloSize; break;
        case SessionFrame::Challenge:
            sized = f.size() >= kChallengeSize && f.size() <= kChallengeSize + 8 * (kMaxEchoes - 1) &&
                    (f.size() - kChallengeSize) % 8 == 0;
            break;
        case SessionFrame::Handshake1: sized = f.size() == kHandshake1Size; break;
        case SessionFrame::Handshake2: sized = f.size() == kHandshake2Size; break;
        case SessionFrame::Transport: return onTransport_(peer, f, now);
        default: return {};
    }
    if (!sized) return {};
    Pair* pair = pair_(peer, now);
    if (!pair || !macOk_(f, *pair)) return {};
    switch (static_cast<SessionFrame>(f[1])) {
        case SessionFrame::Hello: return onHello_(*pair, f, now);
        case SessionFrame::Challenge: return onChallenge_(*pair, f, now);
        case SessionFrame::Handshake1: return onHandshake1_(*pair, f, now);
        default: return onHandshake2_(peer, f, now);
    }
}

bool PeerSessions::due_(const Pair& p, uint64_t now) { return !p.replied || since(now, *p.replied) >= kReplyGapMs; }

// Answers every Hello of this contact that is waiting.
Bytes PeerSessions::challenge_(Pair& pair, uint64_t now) {
    Nonce8 token{};
    if (pair.waiting.empty() || !token_(token, pair.id, now / kTokenSlotMs)) return {};
    Bytes f = header(SessionFrame::Challenge);
    append(f, pair.waiting[0].nonce);
    append(f, token);
    for (size_t i = 1; i < pair.waiting.size(); ++i) append(f, pair.waiting[i].nonce);
    appendMac_(f, pair);
    for (const Waiting& w : pair.waiting) {
        if (pair.answered.size() >= kAnsweredMax) pair.answered.erase(pair.answered.begin());
        pair.answered.push_back(w.nonce);
    }
    pair.replied = now;
    ++pair.round;
    pair.waiting.clear();
    return f;
}

PeerSessions::Rx PeerSessions::onHello_(Pair& pair, const Bytes& f, uint64_t now) {
    const Slot* slot = find_(pair.pub);
    if (slot && slot->init && winsAgainst_(pair.pub)) return {};
    Nonce8 nonce{};
    std::copy_n(f.begin() + 2, nonce.size(), nonce.begin());
    if (std::find(pair.answered.begin(), pair.answered.end(), nonce) != pair.answered.end()) return {};

    Bytes in{'R'};
    append(in, pair.id);
    for (int i = 0; i < 8; ++i) in.push_back(static_cast<uint8_t>(pair.round >> (8 * i)));
    append(in, nonce);
    crypto::Mac16 m{};
    if (!bootMac_(m, in)) return {};
    Waiting w;
    std::copy_n(m.begin(), w.rank.size(), w.rank.begin());
    w.nonce = nonce;
    const auto at =
        std::find_if(pair.waiting.begin(), pair.waiting.end(), [&](const Waiting& x) { return x.rank >= w.rank; });
    if (at == pair.waiting.end() || at->nonce != nonce) {
        pair.waiting.insert(at, w);
        if (pair.waiting.size() > kMaxEchoes) pair.waiting.pop_back();
    }
    // At once when it is this contact's turn; otherwise tick() does it.
    const bool otherFirst = std::any_of(pairs_.begin(), pairs_.end(), [&](const Pair& p) {
        return !p.waiting.empty() && due_(p, now) && p.replied < pair.replied;
    });
    Rx rx;
    if (due_(pair, now) && !otherFirst && challenges_.take(kChallengeBurst, kChallengeRefillMs, now))
        rx.reply = challenge_(pair, now);
    return rx;
}

PeerSessions::Rx PeerSessions::onChallenge_(Pair& pair, const Bytes& f, uint64_t now) {
    Slot* slot = find_(pair.pub);
    if (!slot || !slot->init || slot->init->awaitingHandshake2) return {};
    Initiator& in = *slot->init;
    bool ours = std::equal(in.nonce.begin(), in.nonce.end(), f.begin() + 2);
    for (size_t at = 18; at + kMac < f.size(); at += in.nonce.size())
        ours = ours || std::equal(in.nonce.begin(), in.nonce.end(), f.begin() + static_cast<std::ptrdiff_t>(at));
    if (!ours) return {};
    const uint8_t* token = f.data() + 10;

    noise::Secret e;
    uint32_t index = 0;
    if (!entropy_.fill(e.b.data(), e.b.size()) || !newIndex_(index, slot)) return {};
    auto hs = noise::IKpsk2::initiator(prologue_(token, self_.id, slot->id), self_.priv.b, self_.pub, pair.pub,
                                         psk_.b);
    Bytes payload, msg;
    putU32(payload, index);
    if (!hs.writeMessage1(msg, e.b, payload)) {  // the peer's static key is a low-order point
        slot->init.reset();
        return {};
    }
    in.noise = hs;
    in.localIndex = index;
    in.awaitingHandshake2 = true;
    in.handshake1Sends = 1;
    in.lastSendMs = now;
    in.frame = header(SessionFrame::Handshake1);
    append(in.frame, token, 8);
    append(in.frame, msg);
    appendMac_(in.frame, pair);
    Rx rx;
    rx.reply = in.frame;
    return rx;
}

PeerSessions::Rx PeerSessions::onHandshake1_(Pair& pair, const Bytes& f, uint64_t now) {
    const PublicKey peer = pair.pub;
    const PeerId id = pair.id;
    Slot* slot = find_(peer);
    if (slot && slot->init && winsAgainst_(peer)) return {};

    const uint64_t tick = now / kTokenSlotMs;
    bool fresh = false;
    for (uint64_t t : {tick, tick - 1}) {
        Nonce8 want{};
        if (!token_(want, id, t)) return {};
        uint8_t diff = 0;
        for (size_t i = 0; i < want.size(); ++i) diff = static_cast<uint8_t>(diff | (want[i] ^ f[2 + i]));
        fresh = fresh || diff == 0;
    }
    if (!fresh) return {};

    crypto::Mac16 mac{};
    std::copy_n(f.end() - static_cast<std::ptrdiff_t>(kMac), kMac, mac.begin());
    std::erase_if(pair.seen, [&](const Seen& s) { return since(now, s.ms) > 2 * kTokenSlotMs; });
    if (std::any_of(pair.seen.begin(), pair.seen.end(), [&](const Seen& s) { return s.mac == mac; })) {
        // The same frame again: our Handshake2 was lost, or someone is replaying it.
        if (!slot || !slot->next || slot->nextHandshake1 != mac) return {};
        if (since(now, slot->nextReplyMs) < kReplyGapMs) return {};
        if (since(now, slot->next->createdMs) >= kResponderHalfOpenMs) return {};
        slot->nextReplyMs = now;
        Rx rx;
        rx.reply = slot->nextHandshake2;
        return rx;
    }
    if (pair.seen.size() >= kSeenMax) return {};
    noise::Secret e;
    uint32_t index = 0;
    if (!entropy_.fill(e.b.data(), e.b.size()) || !newIndex_(index, slot)) return {};
    if (!pair.dh.take(kDhBurst, kDhRefillMs, now)) return {};
    pair.seen.push_back({mac, now});
    ++dhMessages_;

    auto hs = noise::IKpsk2::responder(prologue_(f.data() + 2, id, self_.id), self_.priv.b, self_.pub, psk_.b);
    Bytes payload, msg;
    // Stops after one Diffie-Hellman when the static inside is not the key bound to this peer.
    if (!hs.readMessage1(payload, {f.begin() + 10, f.end() - static_cast<std::ptrdiff_t>(kMac)}, &peer)) return {};
    Session s;
    s.remoteIndex = getU32(payload.data());
    s.localIndex = index;
    s.initiator = false;
    s.createdMs = now;
    payload.clear();
    putU32(payload, index);
    if (!hs.writeMessage2(msg, e.b, payload)) return {};
    noise::Secret toResponder, toInitiator;
    hs.split(toResponder, toInitiator);
    s.recvKey = toResponder;
    s.sendKey = toInitiator;

    // Full of other contacts' unconfirmed handshakes: the oldest gives way. Each contact has one.
    if (!(slot && slot->next) && respondingCount() >= kMaxResponding) {
        Slot* oldest = nullptr;
        for (Slot& x : slots_)
            if (x.next && (!oldest || x.next->createdMs < oldest->next->createdMs)) oldest = &x;
        oldest->next.reset();
        oldest->nextHandshake2.clear();
    }
    Slot& dst = obtain_(peer, now);
    dst.lastUsedMs = now;
    dst.nextHandshake2 = header(SessionFrame::Handshake2);
    putU32(dst.nextHandshake2, s.remoteIndex);
    append(dst.nextHandshake2, msg);
    appendMac_(dst.nextHandshake2, pair);
    dst.nextHandshake1 = mac;
    dst.nextReplyMs = now;
    dst.next = s;
    Rx rx;
    rx.reply = dst.nextHandshake2;
    return rx;
}

PeerSessions::Rx PeerSessions::onHandshake2_(const PublicKey& peer, const Bytes& f, uint64_t now) {
    Slot* slot = find_(peer);
    if (!slot || !slot->init || !slot->init->awaitingHandshake2) return {};
    Initiator& in = *slot->init;
    if (getU32(f.data() + 2) != in.localIndex) return {};
    if (in.handshake2Tries >= kMaxHandshake2Tries) return {};
    ++in.handshake2Tries;
    ++dhMessages_;
    noise::IKpsk2 hs = *in.noise;  // a copy: a bad message must not spoil the attempt
    Bytes payload;
    if (!hs.readMessage2(payload, {f.begin() + 6, f.end() - static_cast<std::ptrdiff_t>(kMac)})) return {};
    Session s;
    s.localIndex = in.localIndex;
    s.remoteIndex = getU32(payload.data());
    s.initiator = true;
    s.createdMs = now;
    noise::Secret toResponder, toInitiator;
    hs.split(toResponder, toInitiator);
    s.sendKey = toResponder;
    s.recvKey = toInitiator;
    slot->init.reset();
    install_(*slot, std::move(s), now);
    Rx rx;
    rx.established = true;
    return rx;
}

void PeerSessions::install_(Slot& slot, Session&& s, uint64_t now) {
    if (slot.current) {
        slot.previous = slot.current;
        slot.previousSinceMs = now;
    }
    slot.current = std::move(s);
    slot.lastUsedMs = now;
}

// Derives forward to the frame's epoch on copies and commits only after the tag verifies.
bool PeerSessions::open_(Session& s, Bytes& plain, const Bytes& f, uint64_t now) {
    const uint32_t ctr = getU32(f.data() + 6);
    if (ctr >= kMaxMessages) return false;
    if (s.window != 0 && ctr <= s.highest) {
        const uint32_t back = s.highest - ctr;
        if (back >= kWindow || ((s.window >> back) & 1) != 0) return false;
    }
    const Bytes ad(f.begin(), f.begin() + static_cast<std::ptrdiff_t>(kTransportHeader));
    const Bytes sealed(f.begin() + static_cast<std::ptrdiff_t>(kTransportHeader), f.end());
    const uint32_t epoch = ctr / kEpochMessages;
    if (epoch < s.recvEpoch) {
        if (epoch + 1 != s.recvEpoch || !s.olderKey) return false;
        if (!noise::openAt(plain, s.olderKey->b, ctr, ad, sealed)) return false;
    } else {
        const uint32_t steps = epoch - s.recvEpoch;
        if (steps > kMaxEpochSkip) return false;
        noise::Secret key = s.recvKey, older;
        for (uint32_t i = 0; i < steps; ++i) {
            older = key;
            noise::rekey(key.b);
        }
        if (!noise::openAt(plain, key.b, ctr, ad, sealed)) return false;
        if (steps > 0) {
            s.olderKey = older;
            s.olderSinceMs = now;
            s.recvKey = key;
            s.recvEpoch = epoch;
        }
    }
    if (s.window == 0 || ctr > s.highest) {
        const uint32_t ahead = s.window == 0 ? 0 : ctr - s.highest;
        s.window = ahead >= kWindow ? 0 : s.window << ahead;
        s.highest = ctr;
        s.window |= 1;
    } else {
        s.window |= uint64_t{1} << (s.highest - ctr);
    }
    return true;
}

PeerSessions::Rx PeerSessions::onTransport_(const PublicKey& peer, const Bytes& f, uint64_t now) {
    if (f.size() < kTransportOverhead) return {};
    Slot* slot = find_(peer);
    if (!slot) return {};
    const uint32_t index = getU32(f.data() + 2);
    Rx rx;
    Bytes plain;
    auto tryOpen = [&](std::optional<Session>& s) {
        return s && s->localIndex == index && since(now, s->createdMs) < kSessionLifetimeMs &&
               open_(*s, plain, f, now);
    };
    if (tryOpen(slot->current)) {
        slot->current->waiting = false;
    } else if (tryOpen(slot->previous)) {
        // Receive only; nothing to update.
    } else if (slot->next && since(now, slot->next->createdMs) < kResponderHalfOpenMs && tryOpen(slot->next)) {
        // The initiator is live: this session is confirmed.
        Session s = *slot->next;
        slot->next.reset();
        slot->nextHandshake2.clear();
        const bool ours = slot->current && slot->current->initiator &&
                          since(now, slot->current->createdMs) < kCollisionMs && winsAgainst_(peer);
        if (ours) {  // both completed at once: the lower key's session is the one both sides send on
            slot->previous = s;
            slot->previousSinceMs = now;
        } else {
            slot->init.reset();
            install_(*slot, std::move(s), now);
            rx.established = true;
        }
    } else {
        return {};
    }
    slot->lastUsedMs = now;
    rx.payload = std::move(plain);
    return rx;
}

}  // namespace totem::mesh
