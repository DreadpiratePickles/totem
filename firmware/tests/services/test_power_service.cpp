#include <gtest/gtest.h>

#include <string>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/services/power_service.hpp"
#include "core/services/service.hpp"

TEST(PowerService, SwitchingProfilePublishesEvent) {
    ferrum::Bus bus; totem::boards::SimBoard board; totem::ServiceContext ctx{bus, board};
    totem::PowerService ps; ps.start(ctx);
    std::string got; bus.subscribe("power.profile", [&](const ferrum::Event& e){ got = e.data.as<std::string>(); });
    ps.setProfile(totem::Profile::Expedition);
    EXPECT_EQ(ps.current(), totem::Profile::Expedition);
    EXPECT_EQ(got, "Expedition");
}
TEST(PowerService, PredictedHoursAndGuards) {
    totem::PowerService ps;                        // Daily estDrawMa must be > 0 in the table
    EXPECT_GT(ps.predictedHoursLeft(400.0f), 0.0f);
    EXPECT_FLOAT_EQ(ps.predictedHoursLeft(0.0f), -1.0f);
    EXPECT_FLOAT_EQ(ps.predictedHoursLeft(-5.0f), -1.0f);
}
