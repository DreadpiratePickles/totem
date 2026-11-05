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

TEST(ContactStore, BindIsAuthoritativeUpsert) {
    totem::mesh::MemContactStore s;
    const totem::mesh::PeerId id{{4, 4, 4, 4, 4, 4}};
    totem::mesh::PublicKey oldPub{}, newPub{};
    oldPub[0] = 1;
    newPub[0] = 2;
    s.bind({newPub, id, "N", totem::mesh::Trust::Verified});  // insert
    ASSERT_NE(s.get(id), nullptr);
    EXPECT_EQ(s.get(id)->trust, totem::mesh::Trust::Verified);
    s.add({oldPub, id, "O", totem::mesh::Trust::Unverified});  // add() never rebinds pub
    EXPECT_EQ(s.get(id)->pub, newPub);
    s.bind({oldPub, id, "O2", totem::mesh::Trust::Verified});  // bind() does
    EXPECT_EQ(s.get(id)->pub, oldPub);
    EXPECT_EQ(s.get(id)->name, "O2");
    EXPECT_EQ(s.list().size(), 1u);
}

TEST(ContactStore, UnknownPeerHandling) {
    totem::mesh::MemContactStore s;
    const totem::mesh::PeerId id{{1, 1, 1, 1, 1, 1}};
    EXPECT_EQ(s.get(id), nullptr);
    s.setTrust(id, totem::mesh::Trust::Verified);  // no-op, must not create
    EXPECT_EQ(s.get(id), nullptr);
    EXPECT_TRUE(s.list().empty());
}

TEST(ContactStore, AddReturnsInsertedThenUpdated) {
    totem::mesh::MemContactStore s;
    const totem::mesh::PeerId id{{1, 2, 3, 4, 5, 6}};
    totem::mesh::PublicKey k{};
    k[0] = 0xAA;
    EXPECT_EQ(s.add({k, id, "A", totem::mesh::Trust::Unverified}),
              totem::mesh::AddResult::Inserted);
    EXPECT_EQ(s.add({k, id, "A2", totem::mesh::Trust::Verified}), totem::mesh::AddResult::Updated);
    EXPECT_EQ(s.get(id)->name, "A2");
    EXPECT_EQ(s.get(id)->trust, totem::mesh::Trust::Verified);
}

// TOFU poisoning guard: a different established key for a known id is rejected, unchanged.
TEST(ContactStore, DifferentKeyForKnownIdIsConflictAndChangesNothing) {
    totem::mesh::MemContactStore s;
    const totem::mesh::PeerId id{{1, 2, 3, 4, 5, 6}};
    totem::mesh::PublicKey k1{}, k2{};
    k1[0] = 0x11;
    k2[0] = 0x22;
    s.add({k1, id, "real", totem::mesh::Trust::Verified});
    EXPECT_EQ(s.add({k2, id, "attacker", totem::mesh::Trust::Unverified}),
              totem::mesh::AddResult::KeyConflict);
    EXPECT_EQ(s.get(id)->pub, k1);  // key, name and trust all unchanged
    EXPECT_EQ(s.get(id)->name, "real");
    EXPECT_EQ(s.get(id)->trust, totem::mesh::Trust::Verified);
}

TEST(ContactStore, FirstRealKeyBindsOntoPlaceholderThenResightKeepsIt) {
    totem::mesh::MemContactStore s;
    const totem::mesh::PeerId id{{1, 2, 3, 4, 5, 6}};
    totem::mesh::PublicKey zero{}, real{};
    real[0] = 0x33;
    s.add({zero, id, "tofu", totem::mesh::Trust::Unverified});  // placeholder key
    EXPECT_EQ(s.add({real, id, "named", totem::mesh::Trust::Unverified}),
              totem::mesh::AddResult::Updated);
    EXPECT_EQ(s.get(id)->pub, real);  // first real key is bound
    // A routing-only re-sight (no key) keeps the established key -- not a conflict.
    EXPECT_EQ(s.add({zero, id, "resight", totem::mesh::Trust::Unverified}),
              totem::mesh::AddResult::Updated);
    EXPECT_EQ(s.get(id)->pub, real);
}

TEST(ContactStore, BoundedUnderTofuFlood) {
    using namespace totem::mesh;
    MemContactStore s;
    const size_t over = MemContactStore::kMaxContacts + 50;
    for (size_t i = 0; i < over; ++i) {
        PeerId id{};
        id[0] = static_cast<uint8_t>(i & 0xFF);
        id[1] = static_cast<uint8_t>((i >> 8) & 0xFF);
        s.add({{}, id, "n", Trust::Unverified});  // placeholder pub, TOFU auto-add
    }
    // A rotating-sender flood churns within the cap instead of growing without bound.
    EXPECT_EQ(s.size(), MemContactStore::kMaxContacts);
}

TEST(ContactStore, VerifiedNotEvictedAndFullVerifiedRejectsNewAutoAdd) {
    using namespace totem::mesh;
    MemContactStore s;
    for (size_t i = 0; i < MemContactStore::kMaxContacts; ++i) {
        PublicKey pub{};
        pub[0] = static_cast<uint8_t>(1 + (i & 0x7F));
        pub[1] = static_cast<uint8_t>((i >> 7) + 1);
        PeerId id{};
        id[0] = static_cast<uint8_t>(i & 0xFF);
        id[1] = static_cast<uint8_t>((i >> 8) & 0xFF);
        s.add({pub, id, "v", Trust::Verified});
    }
    ASSERT_EQ(s.size(), MemContactStore::kMaxContacts);
    // No unverified entry to evict -> a new TOFU auto-add is Rejected and changes nothing.
    PeerId fresh{};
    fresh[0] = 0xAB;
    fresh[5] = 0xCD;
    EXPECT_EQ(s.add({{}, fresh, "x", Trust::Unverified}), AddResult::Rejected);
    EXPECT_EQ(s.size(), MemContactStore::kMaxContacts);
    EXPECT_EQ(s.get(fresh), nullptr);
}
