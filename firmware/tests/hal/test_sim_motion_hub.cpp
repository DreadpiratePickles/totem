#include <gtest/gtest.h>

#include <vector>

#include "core/hal/sim_motion_hub.hpp"

using namespace totem::hal;

TEST(SimMotionHub, InjectsAndDrainsFifo) {
    SimMotionHub hub;
    hub.inject(MotionEvent{MotionKind::Step, 10, 5, 0});
    hub.inject(MotionEvent{MotionKind::FallCandidate, 20, 0, 2600});
    hub.inject(MotionEvent{MotionKind::WristRaise, 30, 0, 0});

    std::vector<MotionEvent> out;
    hub.poll(out);
    ASSERT_EQ(out.size(), 3u);
    EXPECT_EQ(out[0].kind, MotionKind::Step);
    EXPECT_EQ(out[0].t_ms, 10u);
    EXPECT_EQ(out[0].count, 5u);
    EXPECT_EQ(out[1].kind, MotionKind::FallCandidate);
    EXPECT_EQ(out[1].magMilliG, 2600);
    EXPECT_EQ(out[2].kind, MotionKind::WristRaise);

    std::vector<MotionEvent> again;
    hub.poll(again);
    EXPECT_TRUE(again.empty());
}
