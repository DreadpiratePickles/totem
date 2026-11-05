#include <gtest/gtest.h>

#include <initializer_list>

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

// A T3 command NEVER auto-executes via plain dispatch -- not Local, not External, and NOT a forged
// Source::Confirmed. The confirmed path is Bus::dispatchConfirmed with a ConfirmTicket (exercised
// end-to-end by the SecurityService latch tests); plain dispatch can never reach a T3 handler.
TEST(BusConfirmed, PlainDispatchNeverRunsTier3) {
    ferrum::Bus bus;
    bool ran = false;
    bus.registerHandler("sec.wipe", ferrum::Tier::T3, flagHandler(ran));
    for (ferrum::Source s :
         {ferrum::Source::Local, ferrum::Source::External, ferrum::Source::Confirmed}) {
        EXPECT_EQ(bus.dispatch({"sec.wipe", std::monostate{}, ferrum::Tier::T3, 1, s}).code, 202);
    }
    EXPECT_FALSE(ran);
}

// A privileged (>= T2) action runs via plain dispatch ONLY for a genuine Local source. External and
// a forged Source::Confirmed are both refused (403) -- the confirmed path is dispatchConfirmed.
TEST(BusConfirmed, PlainDispatchPrivilegedTier2OnlyLocal) {
    ferrum::Bus bus;
    bool ran = false;
    bus.registerHandler("cfg.set", ferrum::Tier::T2, flagHandler(ran));
    EXPECT_EQ(
        bus.dispatch({"cfg.set", std::monostate{}, ferrum::Tier::T2, 1, ferrum::Source::Local}).code,
        0);
    EXPECT_TRUE(ran);
    ran = false;
    for (ferrum::Source s : {ferrum::Source::External, ferrum::Source::Confirmed}) {
        EXPECT_EQ(bus.dispatch({"cfg.set", std::monostate{}, ferrum::Tier::T2, 1, s}).code, 403);
    }
    EXPECT_FALSE(ran);
}

// Low-tier (T0/T1) actions run via plain dispatch for any source (unchanged).
TEST(BusConfirmed, PlainDispatchLowTierRunsForAnySource) {
    ferrum::Bus bus;
    bool ran = false;
    bus.registerHandler("note.ping", ferrum::Tier::T1, flagHandler(ran));
    EXPECT_EQ(bus.dispatch({"note.ping", std::monostate{}, ferrum::Tier::T1, 1,
                            ferrum::Source::External})
                  .code,
              0);
    EXPECT_TRUE(ran);
}
