#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/hal/input_source.hpp"
#include "core/services/input_service.hpp"
#include "core/services/service.hpp"

TEST(InputService, CrownAndTouchInOneTickEmitOrdered) {
    ferrum::Bus bus; totem::boards::SimBoard board; totem::ServiceContext ctx{bus, board};
    totem::InputService in; in.start(ctx);
    std::vector<totem::UiEvent::Kind> kinds;
    bus.subscribe("ui.input", [&](const ferrum::Event& e){
        kinds.push_back(static_cast<totem::UiEvent::Kind>(e.data.get("kind")->as<int64_t>())); });
    board.injectCrownDelta(2);
    board.injectTouch({5,5});
    in.tick();
    ASSERT_EQ(kinds.size(), 2u);
    EXPECT_EQ(kinds[0], totem::UiEvent::CrownRotate);
    EXPECT_EQ(kinds[1], totem::UiEvent::Touch);
}

namespace {
// Stand-in for a future EMG/voice source: proves the seam without any real device.
struct FakeSource : totem::hal::IInputSource {
    void poll(std::vector<totem::UiEvent>& out) override {
        out.push_back({totem::UiEvent::Touch, 0, {9, 9}});
    }
};
}  // namespace

TEST(InputService, AddedSourceEventsFollowBuiltInAndCarryPayload) {
    ferrum::Bus bus; totem::boards::SimBoard board; totem::ServiceContext ctx{bus, board};
    totem::InputService in; in.start(ctx);
    FakeSource fake; in.addSource(&fake);
    std::vector<std::vector<int64_t>> got;  // {kind, delta, x, y}
    bus.subscribe("ui.input", [&](const ferrum::Event& e){
        got.push_back({e.data.get("kind")->as<int64_t>(), e.data.get("delta")->as<int64_t>(),
                       e.data.get("x")->as<int64_t>(), e.data.get("y")->as<int64_t>()}); });
    board.injectCrownDelta(-3);
    board.injectCrownPress();
    board.injectTouch({5, 6});
    in.tick();
    ASSERT_EQ(got.size(), 4u);
    EXPECT_EQ(got[0], (std::vector<int64_t>{totem::UiEvent::CrownRotate, -3, 0, 0}));
    EXPECT_EQ(got[1], (std::vector<int64_t>{totem::UiEvent::CrownPress, 0, 0, 0}));
    EXPECT_EQ(got[2], (std::vector<int64_t>{totem::UiEvent::Touch, 0, 5, 6}));
    EXPECT_EQ(got[3], (std::vector<int64_t>{totem::UiEvent::Touch, 0, 9, 9}));
}

TEST(InputService, IdleTickPublishesNothing) {
    ferrum::Bus bus; totem::boards::SimBoard board; totem::ServiceContext ctx{bus, board};
    totem::InputService in; in.start(ctx);
    int n = 0;
    bus.subscribe("ui.input", [&](const ferrum::Event&){ ++n; });
    in.tick();
    EXPECT_EQ(n, 0);
}
