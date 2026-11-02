#include <gtest/gtest.h>
#include "boards/sim/sim_board.hpp"

TEST(SimBoard, InjectedInputIsReadableOnceAndClock) {
    totem::boards::SimBoard b;
    b.injectCrownDelta(3);
    EXPECT_EQ(b.crown().takeDelta(), 3);
    EXPECT_EQ(b.crown().takeDelta(), 0);           // consumed
    b.injectTouch({10,20});
    auto p = b.touch().poll();
    ASSERT_TRUE(p.has_value()); EXPECT_EQ(p->x, 10);
    EXPECT_GE(b.clock().now_ms(), 0u);
}
