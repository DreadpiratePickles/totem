// Noise_IKpsk2_25519_ChaChaPoly_BLAKE2b against published vectors, then misuse.
#include <gtest/gtest.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <vector>

#include "core/crypto/noise.hpp"
#include "core/crypto/primitives.hpp"
#include "vectors/noise_ikpsk2.hpp"

using namespace totem::crypto;
namespace nv = noise_vectors;

namespace {
using Bytes = std::vector<uint8_t>;

Bytes hex(const char* s) {
    auto nib = [](char c) { return static_cast<uint8_t>(c <= '9' ? c - '0' : c - 'a' + 10); };
    Bytes out;
    for (size_t i = 0; s[i] != 0; i += 2)
        out.push_back(static_cast<uint8_t>(nib(s[i]) << 4 | nib(s[i + 1])));
    return out;
}
template <size_t N>
std::array<uint8_t, N> arr(const char* s) {
    const Bytes b = hex(s);
    std::array<uint8_t, N> a{};
    EXPECT_EQ(b.size(), N);
    std::copy_n(b.begin(), std::min(N, b.size()), a.begin());
    return a;
}
Key32 key(const char* s) { return arr<32>(s); }
Bytes prefix(const Bytes& b, size_t n) { return {b.begin(), b.begin() + static_cast<std::ptrdiff_t>(n)}; }

struct Pair {
    Key32 is = key(nv::kInitStatic), ie = key(nv::kInitEphemeral), rsk = key(nv::kRespStatic),
          re = key(nv::kRespEphemeral), psk = key(nv::kPsk);
    Bytes prologue = hex(nv::kPrologue);
    noise::IKpsk2 i =
        noise::IKpsk2::initiator(prologue, is, x25519PublicKey(is), x25519PublicKey(rsk), psk);
    noise::IKpsk2 r = noise::IKpsk2::responder(prologue, rsk, x25519PublicKey(rsk), psk);
};
}  // namespace

TEST(Noise, Rfc8439AeadVector) {
    const Key32 k = key(nv::kRfcKey);
    const auto nonce = arr<12>(nv::kRfcNonce);
    const Bytes ad = hex(nv::kRfcAad);
    Bytes want = hex(nv::kRfcCipher);
    const Bytes tag = hex(nv::kRfcTag);
    want.insert(want.end(), tag.begin(), tag.end());
    EXPECT_EQ(noise::aeadSealIetf(k, nonce, ad, hex(nv::kRfcPlain)), want);
    Bytes plain;
    EXPECT_TRUE(noise::aeadOpenIetf(plain, k, nonce, ad, want));
    EXPECT_EQ(plain, hex(nv::kRfcPlain));
    for (size_t i = 0; i < want.size(); ++i) {
        Bytes bad = want;
        bad[i] ^= 1;
        EXPECT_FALSE(noise::aeadOpenIetf(plain, k, nonce, ad, bad)) << i;
        EXPECT_TRUE(plain.empty());
    }
    EXPECT_FALSE(noise::aeadOpenIetf(plain, k, nonce, {}, want));
    EXPECT_FALSE(noise::aeadOpenIetf(plain, k, nonce, ad, Bytes(15, 0)));
}

TEST(Noise, CacophonyIKpsk2BothSidesMatchEveryByte) {
    Pair p;
    ASSERT_EQ(x25519PublicKey(p.rsk), key(nv::kInitRemoteStatic));
    Bytes msg, got;
    ASSERT_TRUE(p.i.writeMessage1(msg, p.ie, hex(nv::kMessages[0].payload)));
    EXPECT_EQ(msg, hex(nv::kMessages[0].ciphertext));
    ASSERT_TRUE(p.r.readMessage1(got, hex(nv::kMessages[0].ciphertext)));
    EXPECT_EQ(got, hex(nv::kMessages[0].payload));
    EXPECT_EQ(p.r.remoteStatic(), x25519PublicKey(p.is));
    ASSERT_TRUE(p.r.writeMessage2(msg, p.re, hex(nv::kMessages[1].payload)));
    EXPECT_EQ(msg, hex(nv::kMessages[1].ciphertext));
    ASSERT_TRUE(p.i.readMessage2(got, hex(nv::kMessages[1].ciphertext)));
    EXPECT_EQ(got, hex(nv::kMessages[1].payload));
    EXPECT_EQ(p.i.handshakeHash(), arr<64>(nv::kHandshakeHash));
    EXPECT_EQ(p.r.handshakeHash(), arr<64>(nv::kHandshakeHash));

    noise::Secret i2r, r2i, rI2r, rR2i;
    p.i.split(i2r, r2i);
    p.r.split(rI2r, rR2i);
    EXPECT_EQ(i2r.b, rI2r.b);
    EXPECT_EQ(r2i.b, rR2i.b);
    // Transport messages alternate, initiator first.
    ASSERT_EQ(std::size(nv::kMessages), 6u);
    for (size_t m = 2; m < std::size(nv::kMessages); ++m) {
        const Key32& k = m % 2 == 0 ? i2r.b : r2i.b;
        const uint64_t n = (m - 2) / 2;
        EXPECT_EQ(noise::sealAt(k, n, {}, hex(nv::kMessages[m].payload)), hex(nv::kMessages[m].ciphertext)) << m;
        ASSERT_TRUE(noise::openAt(got, k, n, {}, hex(nv::kMessages[m].ciphertext)));
        EXPECT_EQ(got, hex(nv::kMessages[m].payload));
    }
}

TEST(Noise, EveryByteOfBothHandshakeMessagesIsAuthenticated) {
    Pair p;
    Bytes m1, m2, got;
    ASSERT_TRUE(p.i.writeMessage1(m1, p.ie, {1, 2, 3}));
    for (size_t i = 0; i < m1.size(); ++i) {
        Pair q;
        Bytes bad = m1;
        bad[i] ^= 0x01;
        EXPECT_FALSE(q.r.readMessage1(got, bad)) << i;
    }
    ASSERT_TRUE(p.r.readMessage1(got, m1));
    ASSERT_TRUE(p.r.writeMessage2(m2, p.re, {4}));
    for (size_t i = 0; i < m2.size(); ++i) {
        noise::IKpsk2 trial = p.i;
        Bytes bad = m2;
        bad[i] ^= 0x01;
        EXPECT_FALSE(trial.readMessage2(got, bad)) << i;
    }
    ASSERT_TRUE(p.i.readMessage2(got, m2));  // the failed copies did not disturb the original
}

TEST(Noise, WrongPskIsCaughtInMessage2NotMessage1) {
    // What message 1 authenticates: the static key, not the PSK. The mesh frame MAC exists because of this.
    Pair p;
    Key32 other = p.psk;
    other[0] ^= 1;
    noise::IKpsk2 r = noise::IKpsk2::responder(p.prologue, p.rsk, x25519PublicKey(p.rsk), other);
    Bytes m1, m2, got;
    ASSERT_TRUE(p.i.writeMessage1(m1, p.ie, {}));
    EXPECT_TRUE(r.readMessage1(got, m1));
    ASSERT_TRUE(r.writeMessage2(m2, p.re, {}));
    EXPECT_FALSE(p.i.readMessage2(got, m2));
}

TEST(Noise, WrongPrologueWrongResponderAndUnexpectedStaticAreRefused) {
    Pair p;
    Bytes m1, got;
    ASSERT_TRUE(p.i.writeMessage1(m1, p.ie, {}));
    noise::IKpsk2 r1 = noise::IKpsk2::responder({9}, p.rsk, x25519PublicKey(p.rsk), p.psk);
    EXPECT_FALSE(r1.readMessage1(got, m1));
    noise::IKpsk2 r2 = noise::IKpsk2::responder(p.prologue, p.re, x25519PublicKey(p.re), p.psk);
    EXPECT_FALSE(r2.readMessage1(got, m1));
    Pair q, q2;
    const Key32 someoneElse = x25519PublicKey(p.re);
    EXPECT_FALSE(q.r.readMessage1(got, m1, &someoneElse));
    const Key32 right = x25519PublicKey(p.is);
    EXPECT_TRUE(q2.r.readMessage1(got, m1, &right));
}

TEST(Noise, LowOrderPointsAreRefusedEverywhere) {
    const Key32 zero{};
    Key32 one{};
    one[0] = 1;
    for (const Key32& bad : {zero, one}) {
        Key32 probe{};
        ASSERT_FALSE(x25519SharedChecked(probe, key(nv::kInitStatic), bad));  // really low order
        Pair p;
        Bytes m1, got;
        noise::IKpsk2 i = noise::IKpsk2::initiator(p.prologue, p.is, x25519PublicKey(p.is), bad, p.psk);
        EXPECT_FALSE(i.writeMessage1(m1, p.ie, {}));
        ASSERT_TRUE(p.i.writeMessage1(m1, p.ie, {}));
        Bytes forged = m1;
        std::copy(bad.begin(), bad.end(), forged.begin());
        EXPECT_FALSE(p.r.readMessage1(got, forged));
        Pair q;
        Bytes m2;
        ASSERT_TRUE(q.r.readMessage1(got, m1));
        ASSERT_TRUE(q.r.writeMessage2(m2, q.re, {}));
        std::copy(bad.begin(), bad.end(), m2.begin());
        EXPECT_FALSE(p.i.readMessage2(got, m2));
    }
}

TEST(Noise, TruncatedMessagesAreRefused) {
    Pair p;
    Bytes m1, m2, got;
    ASSERT_TRUE(p.i.writeMessage1(m1, p.ie, {}));
    ASSERT_EQ(m1.size(), noise::IKpsk2::kMsg1Overhead);
    for (size_t n = 0; n < m1.size(); ++n) {
        Pair q;
        EXPECT_FALSE(q.r.readMessage1(got, prefix(m1, n))) << n;
    }
    ASSERT_TRUE(p.r.readMessage1(got, m1));
    ASSERT_TRUE(p.r.writeMessage2(m2, p.re, {}));
    ASSERT_EQ(m2.size(), noise::IKpsk2::kMsg2Overhead);
    for (size_t n = 0; n < m2.size(); ++n) {
        noise::IKpsk2 t = p.i;
        EXPECT_FALSE(t.readMessage2(got, prefix(m2, n))) << n;
    }
}

TEST(Noise, RekeyIsTheSpecDefinition) {
    Key32 k = key(nv::kPsk);
    // REKEY(k) = first 32 bytes of ENCRYPT(k, 2^64-1, zerolen, zeros).
    const Bytes full = noise::sealAt(k, ~0ULL, {}, Bytes(32, 0));
    ASSERT_EQ(full.size(), 48u);
    const Key32 before = k;
    noise::rekey(k);
    EXPECT_NE(k, before);
    EXPECT_TRUE(std::equal(k.begin(), k.end(), full.begin()));
}
