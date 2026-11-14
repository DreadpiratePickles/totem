#include <gtest/gtest.h>

#include "core/mesh/radio_arbiter.hpp"
#include "core/mesh/sim_mesh_adapter.hpp"

TEST(SimMeshAdapter, SendIsObservableAndInjectDelivers) {
    totem::mesh::PeerId me{{1, 1, 1, 1, 1, 1}};
    totem::mesh::SimMeshAdapter a(me);
    std::vector<totem::mesh::MeshPacket> got;
    a.setOnReceive([&](const totem::mesh::MeshPacket& p){ got.push_back(p); });
    EXPECT_TRUE(a.send({0xDE,0xAD}, {{2,2,2,2,2,2}}));
    auto out = a.takeOutbound();
    ASSERT_EQ(out.size(), 1u); EXPECT_EQ(out[0].second, (std::vector<uint8_t>{0xDE,0xAD}));
    a.injectInbound({{2,2,2,2,2,2}}, {0xBE,0xEF});
    a.poll();
    ASSERT_EQ(got.size(), 1u); EXPECT_EQ(got[0].bytes, (std::vector<uint8_t>{0xBE,0xEF}));
}

TEST(SimMeshAdapter, SelfToAndFromAreRecorded) {
    totem::mesh::PeerId me{{1,1,1,1,1,1}}, peer{{2,2,2,2,2,2}};
    totem::mesh::SimMeshAdapter a(me);
    EXPECT_EQ(a.self(), me);
    a.send({0x01}, peer);
    auto out = a.takeOutbound();
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].first, peer);
    EXPECT_TRUE(a.takeOutbound().empty());  // drained
    totem::mesh::MeshPacket seen;
    a.setOnReceive([&](const totem::mesh::MeshPacket& p){ seen = p; });
    a.injectInbound(peer, {0x09});
    EXPECT_EQ(seen.from, totem::mesh::PeerId{});  // not delivered on inject
    a.poll();
    EXPECT_EQ(seen.from, peer);
}

TEST(SimMeshAdapter, PollDeliversAllQueuedOnceInOrder) {
    totem::mesh::PeerId me{{1, 1, 1, 1, 1, 1}};
    totem::mesh::SimMeshAdapter a(me);
    std::vector<uint8_t> order;
    a.setOnReceive([&](const totem::mesh::MeshPacket& p){ order.push_back(p.bytes[0]); });
    a.injectInbound({{2,2,2,2,2,2}}, {1});
    a.injectInbound({{2,2,2,2,2,2}}, {2});
    a.poll();
    a.poll();  // nothing left
    EXPECT_EQ(order, (std::vector<uint8_t>{1, 2}));
}

TEST(SimMeshAdapter, PollWithoutCallbackIsSafe) {
    totem::mesh::PeerId me{{1, 1, 1, 1, 1, 1}};
    totem::mesh::SimMeshAdapter a(me);
    a.injectInbound({{2,2,2,2,2,2}}, {1});
    a.poll();  // no callback set: must not crash
    SUCCEED();
}

TEST(RadioArbiter, PumpPollsCurrentStack) {
    totem::mesh::PeerId me{{1, 1, 1, 1, 1, 1}};
    totem::mesh::SimMeshAdapter a(me);
    int n = 0;
    a.setOnReceive([&](const totem::mesh::MeshPacket&){ ++n; });
    totem::mesh::RadioArbiter arb;
    EXPECT_FALSE(arb.hasCurrent());
    arb.setStack(&a);
    EXPECT_TRUE(arb.hasCurrent());
    EXPECT_EQ(&arb.current(), &a);
    a.injectInbound({{2,2,2,2,2,2}}, {7});
    arb.pump();
    EXPECT_EQ(n, 1);
}

TEST(RadioArbiter, PumpWithNoStackIsSafe) {
    totem::mesh::RadioArbiter arb;  // no stack attached
    EXPECT_FALSE(arb.hasCurrent());
    arb.pump();  // must not dereference a null stack
    SUCCEED();
}
