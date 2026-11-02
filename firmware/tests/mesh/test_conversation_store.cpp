#include <gtest/gtest.h>

#include "core/mesh/mem_conversation_store.hpp"

TEST(ConversationStore, AppendSetDeliveryAndForPeer) {
    totem::mesh::MemConversationStore s;
    totem::mesh::PeerId p{{9,9,9,9,9,9}};
    s.append({1, p, totem::mesh::Dir::Out, "hi", 100, totem::mesh::Delivery::Queued});
    EXPECT_TRUE(s.setDelivery(1, totem::mesh::Delivery::Sent));
    EXPECT_FALSE(s.setDelivery(999, totem::mesh::Delivery::Sent));  // unknown id
    ASSERT_EQ(s.forPeer(p).size(), 1u);
    EXPECT_EQ(s.forPeer(p)[0].delivery, totem::mesh::Delivery::Sent);
}

TEST(ConversationStore, ForPeerFiltersAndAllPreserveInsertionOrder) {
    using namespace totem::mesh;
    MemConversationStore s;
    PeerId a{{1,1,1,1,1,1}};
    PeerId b{{2,2,2,2,2,2}};
    s.append({10, a, Dir::Out, "a1", 1, Delivery::Queued});
    s.append({11, b, Dir::In,  "b1", 2, Delivery::Acked});
    s.append({12, a, Dir::In,  "a2", 3, Delivery::Acked});

    auto fa = s.forPeer(a);
    ASSERT_EQ(fa.size(), 2u);
    EXPECT_EQ(fa[0].id, 10u);
    EXPECT_EQ(fa[1].id, 12u);
    ASSERT_EQ(s.forPeer(b).size(), 1u);
    EXPECT_TRUE(s.forPeer(PeerId{{3,3,3,3,3,3}}).empty());

    auto all = s.all();
    ASSERT_EQ(all.size(), 3u);
    EXPECT_EQ(all[0].id, 10u);
    EXPECT_EQ(all[1].id, 11u);
    EXPECT_EQ(all[2].id, 12u);
    EXPECT_EQ(all[1].body, "b1");
}
