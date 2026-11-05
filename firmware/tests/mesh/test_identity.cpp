#include <gtest/gtest.h>

#include "core/mesh/identity.hpp"

TEST(Identity, DeterministicAndIdDerived) {
    auto a = totem::mesh::Identity::deterministic(1);
    auto b = totem::mesh::Identity::deterministic(1);
    EXPECT_EQ(a.pub, b.pub);
    EXPECT_NE(totem::mesh::Identity::deterministic(2).pub, a.pub);
    EXPECT_EQ(a.id, totem::mesh::peerIdOf(a.pub));
}

TEST(Identity, SafetyNumberIsStableAndOrderIndependent) {
    auto a = totem::mesh::Identity::deterministic(1);
    auto b = totem::mesh::Identity::deterministic(2);
    const std::string s1 = totem::mesh::safetyNumber(a.pub, b.pub);
    EXPECT_EQ(s1, totem::mesh::safetyNumber(b.pub, a.pub));  // order-independent
    EXPECT_EQ(s1.size(), 14u);                               // "nnnn nnnn nnnn"
    auto c = totem::mesh::Identity::deterministic(3);
    EXPECT_NE(s1, totem::mesh::safetyNumber(a.pub, c.pub));  // different pair -> different
}
