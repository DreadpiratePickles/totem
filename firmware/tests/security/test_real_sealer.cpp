#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "core/crypto/primitives.hpp"
#include "core/security/real_sealer.hpp"
#include "fixtures/seeded_entropy.hpp"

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
    if (blob.size() < 73 || blob[0] != RealSealer::kAlgX25519) return std::nullopt;
    Key32 ephPub{};
    for (int i = 0; i < 32; ++i) ephPub[i] = blob[1 + i];
    Nonce24 nonce{};
    for (int i = 0; i < 24; ++i) nonce[i] = blob[33 + i];
    Mac16 mac{};
    for (int i = 0; i < 16; ++i) mac[i] = blob[57 + i];
    std::vector<uint8_t> cipher(blob.begin() + 73, blob.end());

    const Key32 shared = totem::crypto::x25519Shared(ownerSk, ephPub);
    std::vector<uint8_t> keyIn;
    keyIn.insert(keyIn.end(), shared.begin(), shared.end());
    keyIn.insert(keyIn.end(), ephPub.begin(), ephPub.end());
    keyIn.insert(keyIn.end(), ownerPub.begin(), ownerPub.end());
    const auto kd = totem::crypto::blake2b(keyIn);
    Key32 key{};
    for (int i = 0; i < 32; ++i) key[i] = kd[i];

    std::vector<uint8_t> ad{RealSealer::kAlgX25519};
    ad.insert(ad.end(), ephPub.begin(), ephPub.end());
    ad.insert(ad.end(), ownerPub.begin(), ownerPub.end());
    std::vector<uint8_t> out;
    if (!totem::crypto::aeadUnlock(out, key, nonce, ad, mac, cipher)) return std::nullopt;
    return out;
}

Key32 ownerSeed() {
    Key32 sk{};
    sk.fill(0x33);
    return sk;
}

}  // namespace

TEST(RealSealer, OwnerRoundTripsSealedRecord) {
    const Key32 ownerSk = ownerSeed();
    const Key32 ownerPub = totem::crypto::x25519PublicKey(ownerSk);
    totem::fixtures::SeededEntropy entropy(1);
    RealSealer sealer(entropy);

    const auto plain = bytes("HR=72 CT=37.1 at t=1000");
    const auto rec = sealer.seal({ownerPub.begin(), ownerPub.end()}, plain);
    EXPECT_EQ(rec.blob.size(), RealSealer::kHeaderLen + plain.size());

    const auto opened = ownerOpen(ownerSk, ownerPub, rec.blob);
    ASSERT_TRUE(opened.has_value());
    EXPECT_EQ(*opened, plain);
}

TEST(RealSealer, WrongPrivateKeyCannotOpen) {
    const Key32 ownerSk = ownerSeed();
    const Key32 ownerPub = totem::crypto::x25519PublicKey(ownerSk);
    totem::fixtures::SeededEntropy entropy(1);
    RealSealer sealer(entropy);
    const auto rec = sealer.seal({ownerPub.begin(), ownerPub.end()}, bytes("secret"));

    Key32 attackerSk{};
    attackerSk.fill(0x55);
    const Key32 attackerPub = totem::crypto::x25519PublicKey(attackerSk);
    EXPECT_FALSE(ownerOpen(attackerSk, attackerPub, rec.blob).has_value());
}

TEST(RealSealer, TamperedCiphertextRejected) {
    const Key32 ownerSk = ownerSeed();
    const Key32 ownerPub = totem::crypto::x25519PublicKey(ownerSk);
    totem::fixtures::SeededEntropy entropy(1);
    RealSealer sealer(entropy);
    auto rec = sealer.seal({ownerPub.begin(), ownerPub.end()}, bytes("tamper me please"));
    rec.blob.back() ^= 0x01;  // flip a ciphertext byte
    EXPECT_FALSE(ownerOpen(ownerSk, ownerPub, rec.blob).has_value());
}

TEST(RealSealer, FreshEphemeralPerRecord) {
    const Key32 ownerSk = ownerSeed();
    const Key32 ownerPub = totem::crypto::x25519PublicKey(ownerSk);
    totem::fixtures::SeededEntropy entropy(1);
    RealSealer sealer(entropy);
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
    totem::fixtures::SeededEntropy entropy(1);
    RealSealer sealer(entropy);
    const auto plain = bytes("NEEDLE-sensitive-marker");
    const auto rec = sealer.seal({ownerPub.begin(), ownerPub.end()}, plain);
    const std::vector<uint8_t> needle = bytes("NEEDLE");
    const auto it = std::search(rec.blob.begin(), rec.blob.end(), needle.begin(), needle.end());
    EXPECT_EQ(it, rec.blob.end());
}

TEST(RealSealer, RebootDoesNotRepeatTheEphemeralKey) {
    // Two sealers on one generator model a reboot: the sealer keeps no state, the TRNG moves on.
    totem::fixtures::SeededEntropy trng(1);
    const Key32 pub = totem::fixtures::ownerPublic();
    const std::vector<uint8_t> owner(pub.begin(), pub.end());
    RealSealer before(trng), after(trng);
    EXPECT_NE(before.seal(owner, {1}).blob, after.seal(owner, {1}).blob);
}

TEST(RealSealer, RefusesAKeyThatIsNot32Bytes) {
    totem::fixtures::SeededEntropy trng(1);
    RealSealer sealer(trng);
    for (std::size_t n : {0u, 2u, 31u, 33u})
        EXPECT_TRUE(sealer.seal(std::vector<uint8_t>(n, 9), {1}).blob.empty()) << n;
}

TEST(RealSealer, RefusesALowOrderOwnerKey) {
    totem::fixtures::SeededEntropy trng(1);
    RealSealer sealer(trng);
    std::vector<uint8_t> zero(32, 0), one(32, 0);
    one[0] = 1;
    EXPECT_TRUE(sealer.seal(zero, {1}).blob.empty());
    EXPECT_TRUE(sealer.seal(one, {1}).blob.empty());
}

TEST(RealSealer, RefusesWhenEntropyIsNotReady) {
    totem::fixtures::FailingEntropy trng;
    RealSealer sealer(trng);
    EXPECT_TRUE(sealer.seal(std::vector<uint8_t>(32, 9), {1}).blob.empty());
}

TEST(RealSealer, AlgorithmByteIsAuthenticated) {
    totem::fixtures::SeededEntropy trng(1);
    const Key32 pub = totem::fixtures::ownerPublic();
    RealSealer sealer(trng);
    auto blob = sealer.seal({pub.begin(), pub.end()}, bytes("x")).blob;
    ASSERT_TRUE(ownerOpen(totem::fixtures::ownerSecret(), pub, blob));
    EXPECT_EQ(blob[0], RealSealer::kAlgX25519);
    // Re-open with a different algorithm byte in the associated data: must not authenticate.
    Key32 eph{};
    std::copy_n(blob.begin() + 1, 32, eph.begin());
    Nonce24 nonce{};
    std::copy_n(blob.begin() + 33, 24, nonce.begin());
    Mac16 mac{};
    std::copy_n(blob.begin() + 57, 16, mac.begin());
    const Key32 shared = totem::crypto::x25519Shared(totem::fixtures::ownerSecret(), eph);
    std::vector<uint8_t> in(shared.begin(), shared.end());
    in.insert(in.end(), eph.begin(), eph.end());
    in.insert(in.end(), pub.begin(), pub.end());
    const auto h = totem::crypto::blake2b(in);
    Key32 key{};
    std::copy_n(h.begin(), 32, key.begin());
    std::vector<uint8_t> ad{0x02};
    ad.insert(ad.end(), eph.begin(), eph.end());
    ad.insert(ad.end(), pub.begin(), pub.end());
    std::vector<uint8_t> out;
    EXPECT_FALSE(totem::crypto::aeadUnlock(out, key, nonce, ad, mac, {blob.begin() + 73, blob.end()}));
}
