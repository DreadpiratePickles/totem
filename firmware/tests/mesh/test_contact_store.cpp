#include <gtest/gtest.h>

#include "core/mesh/mem_contact_store.hpp"

TEST(ContactStore, AddGetListAndNoTrustDowngrade) {
    totem::mesh::MemContactStore s;
    totem::mesh::Contact c{{}, {{1,2,3,4,5,6}}, "A", totem::mesh::Trust::Verified};
    s.add(c);
    ASSERT_NE(s.get(c.id), nullptr);
    EXPECT_EQ(s.get(c.id)->trust, totem::mesh::Trust::Verified);
    s.add({{}, c.id, "A-again", totem::mesh::Trust::Unverified});  // TOFU re-sight
    EXPECT_EQ(s.get(c.id)->trust, totem::mesh::Trust::Verified);   // not downgraded
    EXPECT_EQ(s.get(c.id)->name, "A-again");                       // name still updated
    EXPECT_EQ(s.list().size(), 1u);
}

TEST(ContactStore, AddUpgradesUnverifiedToVerified) {
    totem::mesh::MemContactStore s;
    const totem::mesh::PeerId id{{9, 9, 9, 9, 9, 9}};
    s.add({{}, id, "B", totem::mesh::Trust::Unverified});
    s.add({{}, id, "B", totem::mesh::Trust::Verified});
    EXPECT_EQ(s.get(id)->trust, totem::mesh::Trust::Verified);
}

TEST(ContactStore, SetTrustIsExplicitAndBidirectional) {
    totem::mesh::MemContactStore s;
    const totem::mesh::PeerId id{{7, 7, 7, 7, 7, 7}};
    s.add({{}, id, "C", totem::mesh::Trust::Unverified});
    s.setTrust(id, totem::mesh::Trust::Verified);
    EXPECT_EQ(s.get(id)->trust, totem::mesh::Trust::Verified);
    s.setTrust(id, totem::mesh::Trust::Unverified);  // explicit downgrade allowed
    EXPECT_EQ(s.get(id)->trust, totem::mesh::Trust::Unverified);
}

TEST(ContactStore, UnknownPeerHandling) {
    totem::mesh::MemContactStore s;
    const totem::mesh::PeerId id{{1, 1, 1, 1, 1, 1}};
    EXPECT_EQ(s.get(id), nullptr);
    s.setTrust(id, totem::mesh::Trust::Verified);  // no-op, must not create
    EXPECT_EQ(s.get(id), nullptr);
    EXPECT_TRUE(s.list().empty());
}
