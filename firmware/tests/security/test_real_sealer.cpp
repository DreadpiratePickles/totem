#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "core/crypto/primitives.hpp"
#include "core/security/real_sealer.hpp"

using namespace totem::security;
using totem::crypto::Key32;
using totem::crypto::Mac16;
using totem::crypto::Nonce24;

namespace {

std::vector<uint8_t> bytes(const std::string& s) { return {s.begin(), s.end()}; }

// Off-device owner side: recompute the shared secret from the ephemeral public key carried in
// the blob and authenticate-decrypt. The DEVICE never has this private key -- this models the
// owner opening their export with the `age`-style private key off-device.
std::optional<std::vector<uint8_t>> ownerOpen(const Key32& ownerSk, const Key32& ownerPub,
                                              const std::vector<uint8_t>& blob) {
    if (blob.size() < 72) return std::nullopt;
    Key32 ephPub{};
    for (int i = 0; i < 32; ++i) ephPub[i] = blob[i];
    Nonce24 nonce{};
    for (int i = 0; i < 24; ++i) nonce[i] = blob[32 + i];
    Mac16 mac{};
    for (int i = 0; i < 16; ++i) mac[i] = blob[56 + i];
    std::vector<uint8_t> cipher(blob.begin() + 72, blob.end());

    const Key32 shared = totem::crypto::x25519Shared(ownerSk, ephPub);
    std::vector<uint8_t> keyIn;
    keyIn.insert(keyIn.end(), shared.begin(), shared.end());
    keyIn.insert(keyIn.end(), ephPub.begin(), ephPub.end());
    keyIn.insert(keyIn.end(), ownerPub.begin(), ownerPub.end());
    const auto kd = totem::crypto::blake2b(keyIn);
    Key32 key{};
    for (int i = 0; i < 32; ++i) key[i] = kd[i];

    std::vector<uint8_t> out;
    if (!totem::crypto::aeadUnlock(out, key, nonce, {}, mac, cipher)) return std::nullopt;
    return out;
}

Key32 ownerSeed() {
    Key32 sk{};
    sk.fill(0x33);
    return sk;
}
Key32 sealerSeed() {
    Key32 s{};
    s.fill(0x01);
    return s;
}

}  // namespace

TEST(RealSealer, OwnerRoundTripsSealedRecord) {
    const Key32 ownerSk = ownerSeed();
    const Key32 ownerPub = totem::crypto::x25519PublicKey(ownerSk);
    RealSealer sealer(sealerSeed());

    const auto plain = bytes("HR=72 CT=37.1 at t=1000");
    const auto rec = sealer.seal({ownerPub.begin(), ownerPub.end()}, plain);
    EXPECT_EQ(rec.blob.size(), 72u + plain.size());

    const auto opened = ownerOpen(ownerSk, ownerPub, rec.blob);
    ASSERT_TRUE(opened.has_value());
    EXPECT_EQ(*opened, plain);
}

TEST(RealSealer, WrongPrivateKeyCannotOpen) {
    const Key32 ownerSk = ownerSeed();
    const Key32 ownerPub = totem::crypto::x25519PublicKey(ownerSk);
    RealSealer sealer(sealerSeed());
    const auto rec = sealer.seal({ownerPub.begin(), ownerPub.end()}, bytes("secret"));

    Key32 attackerSk{};
    attackerSk.fill(0x55);
    const Key32 attackerPub = totem::crypto::x25519PublicKey(attackerSk);
    EXPECT_FALSE(ownerOpen(attackerSk, attackerPub, rec.blob).has_value());
}

TEST(RealSealer, TamperedCiphertextRejected) {
    const Key32 ownerSk = ownerSeed();
    const Key32 ownerPub = totem::crypto::x25519PublicKey(ownerSk);
    RealSealer sealer(sealerSeed());
    auto rec = sealer.seal({ownerPub.begin(), ownerPub.end()}, bytes("tamper me please"));
    rec.blob.back() ^= 0x01;  // flip a ciphertext byte
    EXPECT_FALSE(ownerOpen(ownerSk, ownerPub, rec.blob).has_value());
}

TEST(RealSealer, FreshEphemeralPerRecord) {
    const Key32 ownerSk = ownerSeed();
    const Key32 ownerPub = totem::crypto::x25519PublicKey(ownerSk);
    RealSealer sealer(sealerSeed());
    const auto plain = bytes("same plaintext");
    const auto a = sealer.seal({ownerPub.begin(), ownerPub.end()}, plain);
    const auto b = sealer.seal({ownerPub.begin(), ownerPub.end()}, plain);
    EXPECT_NE(a.blob, b.blob);  // fresh ephemeral key -> different ciphertext
    EXPECT_EQ(*ownerOpen(ownerSk, ownerPub, a.blob), plain);
    EXPECT_EQ(*ownerOpen(ownerSk, ownerPub, b.blob), plain);
}

TEST(RealSealer, BlobDoesNotRevealPlaintext) {
    const Key32 ownerSk = ownerSeed();
    const Key32 ownerPub = totem::crypto::x25519PublicKey(ownerSk);
    RealSealer sealer(sealerSeed());
    const auto plain = bytes("NEEDLE-sensitive-marker");
    const auto rec = sealer.seal({ownerPub.begin(), ownerPub.end()}, plain);
    const std::vector<uint8_t> needle = bytes("NEEDLE");
    const auto it = std::search(rec.blob.begin(), rec.blob.end(), needle.begin(), needle.end());
    EXPECT_EQ(it, rec.blob.end());
}
