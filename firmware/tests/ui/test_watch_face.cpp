// Model-binding test for totem::ui::WatchFace. This is the TDD anchor for Task 9:
// WatchFace::onEvent updates its FaceModel from "time.tick" and "power.profile" bus
// events. No LVGL / no display is involved -- the model is pure data.
#include <gtest/gtest.h>

#include <string>

#include "core/bus/bus.hpp"
#include "core/ui/watch_face.hpp"

TEST(WatchFace, UpdatesModelFromBusEvents) {
    ferrum::Bus bus;
    totem::ui::WatchFace face;
    bus.subscribe("power.profile", [&](const ferrum::Event& e) { face.onEvent(e); });
    bus.subscribe("time.tick", [&](const ferrum::Event& e) { face.onEvent(e); });
    bus.publish({"time.tick", std::string("07:42")});
    bus.publish({"power.profile", std::string("Expedition")});
    EXPECT_EQ(face.model().timeHHMM, "07:42");
    EXPECT_EQ(face.model().profileName, "Expedition");
}
