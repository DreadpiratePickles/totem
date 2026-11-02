#include <gtest/gtest.h>

#include "core/bus/bus.hpp"
#include "core/bus/command.hpp"

namespace {
ferrum::Bus::Handler flagHandler(bool& ran) {
    return [&ran](const ferrum::Command&) {
        ran = true;
        return ferrum::CommandResult{0, std::monostate{}};
    };
}
}  // namespace

TEST(BusConfirmed, ConfirmedRunsTier3) {
    ferrum::Bus bus; bool ran = false;
    bus.registerHandler("sec.wipe", ferrum::Tier::T3, flagHandler(ran));
    auto r = bus.dispatch({"sec.wipe", std::monostate{}, ferrum::Tier::T3, 1, ferrum::Source::Confirmed});
    EXPECT_EQ(r.code, 0);
    EXPECT_TRUE(ran);
}

TEST(BusConfirmed, LocalAndExternalTier3StillChallenge) {
    ferrum::Bus bus; bool ran = false;
    bus.registerHandler("sec.wipe", ferrum::Tier::T3, flagHandler(ran));
    auto local = bus.dispatch({"sec.wipe", std::monostate{}, ferrum::Tier::T3, 1, ferrum::Source::Local});
    EXPECT_EQ(local.code, 202);
    auto ext = bus.dispatch({"sec.wipe", std::monostate{}, ferrum::Tier::T3, 1, ferrum::Source::External});
    EXPECT_EQ(ext.code, 202);
    EXPECT_FALSE(ran);
}

TEST(BusConfirmed, ConfirmedPrivilegedTier2Runs) {
    ferrum::Bus bus; bool ran = false;
    bus.registerHandler("cfg.set", ferrum::Tier::T2, flagHandler(ran));
    auto r = bus.dispatch({"cfg.set", std::monostate{}, ferrum::Tier::T2, 1, ferrum::Source::Confirmed});
    EXPECT_EQ(r.code, 0);
    EXPECT_TRUE(ran);
}

TEST(BusConfirmed, ExternalPrivilegedTier2Still403) {
    ferrum::Bus bus; bool ran = false;
    bus.registerHandler("cfg.set", ferrum::Tier::T2, flagHandler(ran));
    auto r = bus.dispatch({"cfg.set", std::monostate{}, ferrum::Tier::T2, 1, ferrum::Source::External});
    EXPECT_EQ(r.code, 403);
    EXPECT_FALSE(ran);
}
