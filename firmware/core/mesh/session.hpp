#pragma once

// totem::mesh per-peer sessions: Noise_IKpsk2 between two contacts that hold each other's X25519 key.
// The mesh link key is the PSK. No radio, no bus, no contacts here: the caller passes in frames from a
// peer whose key it has bound and transmits what comes back. RAM only; a reboot re-handshakes.
//
// Version 3 frames. All integers little endian. Every control frame ends in a 16-byte keyed BLAKE2b
// MAC over (receiver pub, the rest of the frame), under a key only the two ends can derive:
// BLAKE2b-512("TOTEM mesh v3 pair mac", link key, X25519(s_a, s_b), lower pub, higher pub)[0:32].
//
//   Hello      26  ver type nonce[8] mac[16]
//   Challenge  34  ver type nonce[8] token[8] nonce[8]*n mac[16]    nonces echo Hellos; n <= 7, so at most 90
//   Handshake1 126 ver type token[8] noise[32+48+(4+16)] mac[16]    payload = initiator's index
//   Handshake2 74  ver type index[4] noise[32+(4+16)] mac[16]       index = initiator's, payload = responder's
//   Transport  26+n ver type index[4] counter[4] sealed[n+16]       index = receiver's, AD = first 10 bytes
//
// Why there is a MAC and a Hello. IKpsk2 message 1 reaches a responder that does a Diffie-Hellman before it
// can reject anything, and the PSK is not mixed in until message 2. So anyone able to transmit could make
// this node do X25519, and any holder of the link key could get in the way of any pair.
// - The pair MAC stops new frames from anybody but the peer itself, other link-key holders included. Its
//   key costs one X25519 per bound contact and power cycle and is then cached (pairs_, RAM only), and so
//   is the failure when a contact's key is a low-order point. Past kMaxPairs contacts the least recently
//   heard is derived again, one per 2 s over all contacts.
// - The token stops recorded Handshake1: a keyed hash, under a secret drawn at boot, of the peer and a 20 s
//   time slot. A recording is dead after 40 s and is in Pair::seen until then.
// So no forged or recorded frame reaches a Diffie-Hellman except that one per contact. What a bound contact
// itself can spend is its own Pair::dh (burst 8, one per 2 s) and one unconfirmed slot.
//
// Hellos are the one thing a recording can still get answered, so they are answered without keeping a slot
// for any of them:
// - An exact repeat of an answered Hello costs nothing: the last 32 answered nonces per contact are kept.
// - At most one Challenge per contact per 4 s, and 1 per second over all contacts (burst 8). Contacts are
//   served in the order of their last answer, so no contact's recordings can use up another's turn.
// - Hellos inside the gap wait. One Challenge then answers up to 8 of them at once. When more than 8
//   different ones wait, 8 are drawn uniformly by a keyed hash, so how often or when a recording is
//   transmitted does not change its chance. Every genuine retry is a new Hello.
// - A Challenge is never longer than 34 bytes plus 8 for each further 26-byte Hello heard.
// Residual: with D different unanswered recordings of that contact arriving between two answers, a genuine
// Hello is in the next one with probability min(1, 8/(D+1)); D is bounded by air time (about 65 per 4 s at
// SF7/125 kHz with the channel full, 12 %). Whoever can fill the channel can jam it outright for the same
// air time, which no protocol here prevents. Recordings of many contacts are cheaper than that: the 1 per
// second is shared, so a turn takes up to N seconds with N contacts recorded, and one Hello a second (about
// 6 % of the air) from 34 recordings of each made 3 of 12 texts fail with N = 40 and 7 of 12 with N = 80. A
// text waits 20 s, then Failed.
// A forged Transport frame costs at most 8 REKEYs and one tag check.
//
// Time: everything runs on time_(), which advances with the caller's clock and never goes back. All calls
// must use one clock: two that differ by more than 10 s make it run fast, and sessions expire early. A clock
// step backwards stops nothing for longer than 10 s and revives no token; lifetimes count elapsed time only.
//
// Simultaneous open: the node with the lower public key wins. It ignores the peer's Hello and
// Handshake1 while its own handshake is running; the other node answers and keeps its own attempt until
// a session is confirmed, so an unauthenticated frame never cancels anything. If both complete, both
// sides keep the lower key's session for sending and the other for receiving for 30 s.
//
// Forward secrecy inside a session: each direction's key is replaced by Noise REKEY every 16 messages
// and the old one wiped. The epoch is counter / 16, so the receiver cannot lose step: it derives
// forward, and commits only after the tag verifies. It keeps one older epoch for reordering and stores
// no skipped-message keys; at most 8 epochs may be skipped (more than 112 consecutive losses forces a
// new handshake). There is no per-message ratchet with key storage, and no DH ratchet: LoRa loses and
// reorders whole bursts and a DH step needs an answer. Time is bounded by the session lifetime instead:
// a new handshake, which is a full DH step, after 30 min or 768 messages of use, and every session is
// wiped at 60 min or 1024 messages.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "core/crypto/entropy.hpp"
#include "core/crypto/noise.hpp"
#include "core/crypto/primitives.hpp"
#include "core/mesh/identity.hpp"
#include "core/mesh/wire.hpp"

namespace totem::mesh {

inline constexpr uint8_t kSessionVersion = 3;
enum class SessionFrame : uint8_t { Hello = 0, Challenge = 1, Handshake1 = 2, Handshake2 = 3, Transport = 4 };

inline constexpr size_t kHelloSize = 2 + 8 + 16;
inline constexpr size_t kChallengeSize = 2 + 8 + 8 + 16;  // answering one Hello
inline constexpr size_t kMaxEchoes = 8;                   // Hellos answered by one Challenge
inline constexpr size_t kHandshake1Size = 2 + 8 + crypto::noise::IKpsk2::kMsg1Overhead + 4 + 16;
inline constexpr size_t kHandshake2Size = 2 + 4 + crypto::noise::IKpsk2::kMsg2Overhead + 4 + 16;
inline constexpr size_t kTransportHeader = 2 + 4 + 4;
inline constexpr size_t kTransportOverhead = kTransportHeader + 16;  // 26
static_assert(kTransportOverhead + kFrameHeaderSize + kMaxBody <= kLoRaMaxPayload);  // 238
static_assert(kHandshake1Size <= kLoRaMaxPayload);

class PeerSessions {
public:
    static constexpr size_t kMaxPeers = 16;
    static constexpr size_t kMaxInitiating = 8;
    static constexpr size_t kMaxResponding = 8;  // answered, not yet confirmed
    static constexpr uint64_t kRetryMs = 5000;
    static constexpr int kMaxSends = 4;  // timed transmissions per handshake
    static constexpr uint64_t kResponderHalfOpenMs = 20000;
    static constexpr uint32_t kEpochMessages = 16;
    static constexpr uint32_t kMaxEpochSkip = 8;
    static constexpr uint32_t kWindow = 64;
    static constexpr uint32_t kRekeyAfterMessages = 768;
    static constexpr uint32_t kMaxMessages = 1024;
    static constexpr uint64_t kRekeyAfterMs = 30 * 60 * 1000;
    static constexpr uint64_t kSessionLifetimeMs = 60 * 60 * 1000;
    static constexpr uint64_t kPreviousSessionMs = 30000;
    static constexpr uint64_t kPreviousEpochMs = 60000;
    static constexpr uint64_t kUnansweredMs = 2 * kRetryMs;
    static constexpr uint64_t kCollisionMs = 10000;
    static constexpr uint64_t kTokenSlotMs = 20000;
    static constexpr uint64_t kReplyGapMs = 4000;  // below kRetryMs, so an honest retry is answered
    static constexpr uint32_t kDhBurst = 8;
    static constexpr uint64_t kDhRefillMs = 2000;
    static constexpr int kMaxHandshake2Tries = 4;
    static constexpr size_t kSeenMax = 32;      // per contact; the budget allows 8 + 40 s / 2 s
    static constexpr size_t kAnsweredMax = 32;  // per contact
    static constexpr uint32_t kChallengeBurst = 8;  // over all contacts
    static constexpr uint64_t kChallengeRefillMs = 1000;
    static constexpr size_t kMaxPairs = 256;  // MemContactStore::kMaxContacts
    static constexpr uint64_t kClockSlackMs = 10000;

    struct Rx {
        std::vector<uint8_t> reply;                   // transmit to the peer when not empty
        bool established = false;                     // a session is now usable for sending
        std::optional<std::vector<uint8_t>> payload;  // authenticated plaintext; may be empty
    };
    struct Out {
        PeerId to{};
        std::vector<uint8_t> bytes;
    };

    // `entropy` must outlive this object. The identity and key are copied and wiped on destruction.
    PeerSessions(const Identity& self, const crypto::Key32& psk, crypto::IEntropy& entropy);
    ~PeerSessions() = default;  // every secret member wipes itself
    PeerSessions(const PeerSessions&) = delete;
    PeerSessions& operator=(const PeerSessions&) = delete;

    // The next transport frame for the peer, or nullopt when there is no usable session.
    std::optional<std::vector<uint8_t>> seal(const PublicKey& peer, const std::vector<uint8_t>& plain,
                                             bool expectsReply, uint64_t clock);
    // True when there is no session, or it is due for replacement, or it has gone unanswered.
    bool needsHandshake(const PublicKey& peer, uint64_t clock);
    // Starts a handshake and returns its first frame; empty when one is already running, when the peer
    // has just started one, at the cap, or without entropy.
    std::vector<uint8_t> initiate(const PublicKey& peer, uint64_t clock);
    // A version 3 frame that claims to be from `peer`.
    Rx receive(const PublicKey& peer, const std::vector<uint8_t>& frame, uint64_t clock);
    // Retries, waiting Challenges, expiry and wiping. Returns frames to transmit.
    std::vector<Out> tick(uint64_t clock);
    // Wipes everything held for the peer / for peers the predicate rejects.
    void forget(const PeerId& id);
    template <class Keep>
    void retain(Keep keep) {
        for (size_t i = slots_.size(); i-- > 0;)
            if (!keep(slots_[i].pub)) eraseSlot_(i);
        std::erase_if(pairs_, [&](const Pair& p) { return !keep(p.pub); });
    }

    bool hasSession(const PublicKey& peer) const;
    size_t peerCount() const { return slots_.size(); }
    size_t initiatingCount() const;
    size_t respondingCount() const;
    // Handshake messages that have cost an X25519 operation as receiver. For tests and diagnostics.
    uint32_t dhMessages() const { return dhMessages_; }
    // Contacts whose pair MAC key is held, and how often one was derived (one X25519 each).
    size_t pairCount() const;
    uint32_t pairDerivations() const { return pairDerivations_; }

private:
    using Bytes = std::vector<uint8_t>;

    struct Session {
        uint32_t localIndex = 0;
        uint32_t remoteIndex = 0;
        bool initiator = false;
        uint64_t createdMs = 0;
        crypto::noise::Secret sendKey;
        uint32_t sendCounter = 0;
        crypto::noise::Secret recvKey;  // key of recvEpoch
        uint32_t recvEpoch = 0;
        std::optional<crypto::noise::Secret> olderKey;  // key of recvEpoch - 1
        uint64_t olderSinceMs = 0;
        uint32_t highest = 0;
        uint64_t window = 0;  // bit i = counter (highest - i) was received
        bool waiting = false;  // sent something that expects a reply, nothing heard since
        uint64_t waitingSinceMs = 0;
    };
    struct Initiator {
        bool awaitingHandshake2 = false;
        std::array<uint8_t, 8> nonce{};
        uint32_t localIndex = 0;
        std::optional<crypto::noise::IKpsk2> noise;
        Bytes frame;  // last frame, for retries
        uint64_t lastSendMs = 0;
        int sends = 0;           // timed transmissions, Hello or Handshake1
        int handshake1Sends = 0;
        int handshake2Tries = 0;
    };
    struct Slot {
        PublicKey pub{};
        PeerId id{};
        std::optional<Session> current;
        std::optional<Session> previous;  // receive only
        uint64_t previousSinceMs = 0;
        std::optional<Session> next;      // answered, waiting for the initiator's first transport frame
        crypto::Mac16 nextHandshake1{};   // MAC of the Handshake1 that made `next`
        Bytes nextHandshake2;
        uint64_t nextReplyMs = 0;
        std::optional<Initiator> init;
        uint64_t lastUsedMs = 0;
    };
    struct Seen {
        crypto::Mac16 mac{};
        uint64_t ms = 0;
    };
    struct Bucket {
        uint32_t level = 0;
        uint64_t ms = 0;
        bool take(uint32_t cap, uint64_t refillMs, uint64_t now);
    };
    using Nonce8 = std::array<uint8_t, 8>;
    struct Waiting {
        Nonce8 rank{};
        Nonce8 nonce{};
    };
    // What is kept for a bound contact whether or not there is a session.
    struct Pair {
        PublicKey pub{};
        PeerId id{};
        bool usable = false;  // false: a low-order key; kept so that it is not derived again
        crypto::noise::Secret mac;
        uint64_t usedMs = 0;
        Bucket dh{kDhBurst, 0};
        std::vector<Seen> seen;           // Handshake1 MACs accepted while their token is still valid
        std::optional<uint64_t> replied;  // last Challenge
        uint64_t round = 0;               // Challenges sent
        std::vector<Nonce8> answered;     // oldest first
        std::vector<Waiting> waiting;     // at most kMaxEchoes, lowest rank first
    };

    Slot* find_(const PublicKey& peer);
    const Slot* find_(const PublicKey& peer) const;
    Slot& obtain_(const PublicKey& peer, uint64_t now);
    void eraseSlot_(size_t i);
    bool winsAgainst_(const PublicKey& peer) const { return self_.pub < peer; }
    bool newIndex_(uint32_t& out, const Slot* slot);
    uint64_t time_(uint64_t clock);
    Pair* pair_(const PublicKey& peer, uint64_t now);  // invalidated by the next call for another peer
    void appendMac_(Bytes& frame, const Pair& pair) const;
    bool macOk_(const Bytes& frame, const Pair& pair) const;
    bool bootMac_(crypto::Mac16& out, const Bytes& in);
    bool token_(Nonce8& out, const PeerId& peer, uint64_t slot);
    static bool due_(const Pair& pair, uint64_t now);
    Bytes challenge_(Pair& pair, uint64_t now);
    Bytes prologue_(const uint8_t token[8], const PeerId& initiator, const PeerId& responder) const;
    bool startHello_(Initiator& in, const Pair& pair);

    Rx onHello_(Pair& pair, const Bytes& f, uint64_t now);
    Rx onChallenge_(Pair& pair, const Bytes& f, uint64_t now);
    Rx onHandshake1_(Pair& pair, const Bytes& f, uint64_t now);
    Rx onHandshake2_(const PublicKey& peer, const Bytes& f, uint64_t now);
    Rx onTransport_(const PublicKey& peer, const Bytes& f, uint64_t now);
    static bool open_(Session& s, Bytes& plain, const Bytes& frame, uint64_t now);
    static Bytes sealWith_(Session& s, const Bytes& plain);
    void install_(Slot& slot, Session&& s, uint64_t now);

    struct Self {
        PublicKey pub{};
        crypto::noise::Secret priv;
        PeerId id{};
    } self_;
    crypto::noise::Secret psk_;
    crypto::IEntropy& entropy_;
    std::optional<crypto::noise::Secret> bootSecret_;  // drawn on first use
    std::vector<Slot> slots_;
    std::vector<Pair> pairs_;
    Bucket challenges_{kChallengeBurst, 0};
    Bucket derivations_{static_cast<uint32_t>(kMaxPairs), 0};
    uint64_t lastClock_ = 0;
    uint64_t timeMs_ = 0;
    uint32_t dhMessages_ = 0;
    uint32_t pairDerivations_ = 0;
};

}  // namespace totem::mesh
