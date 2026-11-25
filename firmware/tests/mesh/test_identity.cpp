#include <gtest/gtest.h>

#include "core/mesh/identity.hpp"
#include "fixtures/seeded_entropy.hpp"

TEST(Identity, DeterministicAndIdDerived) {
    auto a = totem::fixtures::identity(1);
    auto b = totem::fixtures::identity(1);
    EXPECT_EQ(a.pub, b.pub);
    EXPECT_NE(totem::fixtures::identity(2).pub, a.pub);
    EXPECT_EQ(a.id, totem::mesh::peerIdOf(a.pub));
}

TEST(Identity, SafetyNumberIsStableAndOrderIndependent) {
    auto a = totem::fixtures::identity(1);
    auto b = totem::fixtures::identity(2);
    const std::string s1 = totem::mesh::safetyNumber(a.pub, b.pub);
    EXPECT_EQ(s1, totem::mesh::safetyNumber(b.pub, a.pub));  // order-independent
    EXPECT_EQ(s1.size(), 14u);                               // "nnnn nnnn nnnn"
    auto c = totem::fixtures::identity(3);
    EXPECT_NE(s1, totem::mesh::safetyNumber(a.pub, c.pub));  // different pair -> different
}

TEST(Identity, GenerateMakesARealX25519KeyPair) {
    totem::fixtures::SeededEntropy trng(1);
    const auto a = totem::mesh::Identity::generate(trng);
    const auto b = totem::mesh::Identity::generate(trng);
    ASSERT_TRUE(a && b);
    EXPECT_EQ(a->pub, totem::crypto::x25519PublicKey(a->priv));
    EXPECT_EQ(totem::crypto::x25519Shared(a->priv, b->pub), totem::crypto::x25519Shared(b->priv, a->pub));
    EXPECT_NE(a->pub, b->pub);
}

TEST(Identity, GenerateRefusesWithoutEntropy) {
    totem::fixtures::FailingEntropy trng;
    EXPECT_FALSE(totem::mesh::Identity::generate(trng));
}
