#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/crypto/primitives.hpp"

using namespace totem::crypto;

namespace {
std::vector<uint8_t> bytes(const std::string& s) { return {s.begin(), s.end()}; }
}  // namespace

TEST(Crypto, X25519EcdhAgrees) {
    Key32 ask{};
    ask.fill(0x11);
    Key32 bsk{};
    bsk.fill(0x22);
    const Key32 apk = x25519PublicKey(ask);
    const Key32 bpk = x25519PublicKey(bsk);
    EXPECT_NE(apk, bpk);
    // Both sides derive the same shared secret.
    EXPECT_EQ(x25519Shared(ask, bpk), x25519Shared(bsk, apk));
}

TEST(Crypto, AeadRoundTripAndTamperRejects) {
    Key32 key{};
    key.fill(0x42);
    Nonce24 nonce{};
    nonce.fill(7);
    const auto ad = bytes("header");
    const auto plain = bytes("sealed telemetry record");

    std::vector<uint8_t> cipher;
    Mac16 mac{};
    aeadLock(cipher, mac, key, nonce, ad, plain);
    EXPECT_EQ(cipher.size(), plain.size());
    EXPECT_NE(cipher, plain);

    std::vector<uint8_t> out;
    ASSERT_TRUE(aeadUnlock(out, key, nonce, ad, mac, cipher));
    EXPECT_EQ(out, plain);

    Mac16 bad = mac;
    bad[0] ^= 0x01;
    std::vector<uint8_t> out2;
    EXPECT_FALSE(aeadUnlock(out2, key, nonce, ad, bad, cipher));
    EXPECT_TRUE(out2.empty());
}

TEST(Crypto, Blake2bDeterministicAndSensitive) {
    EXPECT_EQ(blake2b(bytes("totem")), blake2b(bytes("totem")));
    EXPECT_NE(blake2b(bytes("totem")), blake2b(bytes("toteN")));
}

TEST(Crypto, Ed25519SignCheckRoundTrip) {
    Key32 sk{};
    sk.fill(0x99);
    const Key32 pk = ed25519PublicKey(sk);
    const auto msg = bytes("segment hash");
    const Sig64 sig = ed25519Sign(sk, msg);
    EXPECT_TRUE(ed25519Check(pk, sig, msg));

    auto tampered = msg;
    tampered[0] ^= 0x01;
    EXPECT_FALSE(ed25519Check(pk, sig, tampered));
}

TEST(Crypto, Equal32ConstantTimeCompare) {
    Key32 a{};
    a.fill(0x5A);
    Key32 b = a;
    EXPECT_TRUE(equal32(a, b));
    b[31] ^= 0x01;
    EXPECT_FALSE(equal32(a, b));
}
