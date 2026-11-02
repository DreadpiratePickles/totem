#include <gtest/gtest.h>

#include "core/bus/bus.hpp"
#include "core/bus/command.hpp"

TEST(BusCommands, DispatchesRegisteredHandler) {
    ferrum::Bus bus; bool ran=false;
    bus.registerHandler("ui.select", ferrum::Tier::T0,
        [&](const ferrum::Command&){ ran=true; return ferrum::CommandResult{0, std::monostate{}}; });
    auto r = bus.dispatch({"ui.select", std::monostate{}, ferrum::Tier::T0, 1, ferrum::Source::Local});
    EXPECT_EQ(r.code, 0); EXPECT_TRUE(ran);
}
TEST(BusCommands, UnknownActionReturns404) {
    ferrum::Bus bus;
    EXPECT_EQ(bus.dispatch({"nope", std::monostate{}, ferrum::Tier::T0, 1, ferrum::Source::Local}).code, 404);
}
TEST(BusCommands, Tier3ReturnsChallengeAndDoesNotRun) {
    ferrum::Bus bus; bool ran=false;
    bus.registerHandler("sec.wipe", ferrum::Tier::T3,
        [&](const ferrum::Command&){ ran=true; return ferrum::CommandResult{0, std::monostate{}}; });
    auto r = bus.dispatch({"sec.wipe", std::monostate{}, ferrum::Tier::T3, 1, ferrum::Source::Local});
    EXPECT_EQ(r.code, 202); EXPECT_FALSE(ran);
}

TEST(BusCommands, EffectiveTierUsesRegisteredWhenCallerUnderclaims) {
    ferrum::Bus bus; bool ran=false;
    bus.registerHandler("sec.x", ferrum::Tier::T3,
        [&](const ferrum::Command&){ ran=true; return ferrum::CommandResult{0,std::monostate{}}; });
    auto r = bus.dispatch({"sec.x", std::monostate{}, ferrum::Tier::T0, 1, ferrum::Source::Local});
    EXPECT_EQ(r.code, 202);           // registered T3 wins over caller-claimed T0
    EXPECT_FALSE(ran);
}
TEST(BusCommands, ExternalSourceCannotRunPrivilegedAction) {
    ferrum::Bus bus; bool ran=false;
    bus.registerHandler("cfg.set", ferrum::Tier::T2,
        [&](const ferrum::Command&){ ran=true; return ferrum::CommandResult{0,std::monostate{}}; });
    auto r = bus.dispatch({"cfg.set", std::monostate{}, ferrum::Tier::T0, 1, ferrum::Source::External});
    EXPECT_EQ(r.code, 403);
    EXPECT_FALSE(ran);
}
TEST(BusCommands, LocalTier0StillRuns) {
    ferrum::Bus bus; bool ran=false;
    bus.registerHandler("ui.select", ferrum::Tier::T0,
        [&](const ferrum::Command&){ ran=true; return ferrum::CommandResult{0,std::monostate{}}; });
    EXPECT_EQ(bus.dispatch({"ui.select", std::monostate{}, ferrum::Tier::T0, 1, ferrum::Source::Local}).code, 0);
    EXPECT_TRUE(ran);
}
