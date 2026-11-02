#include <gtest/gtest.h>

#include "core/mesh/identity.hpp"

TEST(Identity, DeterministicAndIdDerived) {
    auto a = totem::mesh::Identity::deterministic(1);
    auto b = totem::mesh::Identity::deterministic(1);
    EXPECT_EQ(a.pub, b.pub);
    EXPECT_NE(totem::mesh::Identity::deterministic(2).pub, a.pub);
    EXPECT_EQ(a.id, totem::mesh::peerIdOf(a.pub));
}
