#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/services/security_service.hpp"

namespace {
using namespace totem;
using ferrum::Command;
using ferrum::Source;
using ferrum::Tier;
using ferrum::Value;

struct Rig {
    ferrum::Bus bus;
    boards::SimBoard board;
    ServiceContext ctx{bus, board};
    SecurityService svc;
    std::vector<ferrum::Event> trust, sealed, config;
    uint32_t nonce = 1;

    Rig() {
        svc.start(ctx);
        bus.subscribe("security.trust", [this](const ferrum::Event& e) { trust.push_back(e); });
        bus.subscribe("security.sealed", [this](const ferrum::Event& e) { sealed.push_back(e); });
        bus.subscribe("security.config", [this](const ferrum::Event& e) { config.push_back(e); });
    }

    ferrum::CommandResult send(const std::string& action, Value args, Tier tier = Tier::T1,
                               Source src = Source::Local) {
        return bus.dispatch(Command{action, std::move(args), tier, nonce++, src});
    }
};

int64_t intField(const ferrum::Event& e, const char* key) {
    const Value* v = e.data.get(key);
    return v && v->is<int64_t>() ? v->as<int64_t>() : -999;
}

Value wristArg(bool present) { return Value(Value::Map{{"present", Value(present)}}); }
Value dataArg(std::vector<uint8_t> b) { return Value(Value::Map{{"data", Value(std::move(b))}}); }

}  // namespace

TEST(SecurityService, NameIsSecurity) {
    SecurityService svc;
    EXPECT_STREQ(svc.name(), "security");
}

TEST(SecurityService, WristTogglesTrustEvents) {
    Rig r;
    EXPECT_EQ(r.send("security.wrist", wristArg(true)).code, 0);
    ASSERT_EQ(r.trust.size(), 1u);
    EXPECT_EQ(intField(r.trust[0], "state"), 1);
    EXPECT_EQ(r.svc.trust(), security::Trust::Unlocked);

    EXPECT_EQ(r.send("security.wrist", wristArg(false)).code, 0);
    ASSERT_EQ(r.trust.size(), 2u);
    EXPECT_EQ(intField(r.trust[1], "state"), 0);
    EXPECT_EQ(r.svc.trust(), security::Trust::Locked);
}

TEST(SecurityService, WristEmitsOnlyOnTransition) {
    Rig r;
    EXPECT_EQ(r.send("security.wrist", wristArg(false)).code, 0);  // already Locked
    EXPECT_TRUE(r.trust.empty());
    EXPECT_EQ(r.send("security.wrist", wristArg(true)).code, 0);
    EXPECT_EQ(r.send("security.wrist", wristArg(true)).code, 0);  // already Unlocked
    EXPECT_EQ(r.trust.size(), 1u);
}

TEST(SecurityService, WristBadArgsRejected) {
    Rig r;
    EXPECT_EQ(r.send("security.wrist", Value(Value::Map{})).code, SecurityService::kBadArgs);
    EXPECT_EQ(r.send("security.wrist", Value(Value::Map{{"present", Value(int64_t{1})}})).code,
              SecurityService::kBadArgs);
    EXPECT_EQ(r.send("security.wrist", Value()).code, SecurityService::kBadArgs);
    EXPECT_TRUE(r.trust.empty());
    EXPECT_EQ(r.svc.trust(), security::Trust::Locked);
}

TEST(SecurityService, SealLogAppendsAndEmitsCount) {
    Rig r;
    EXPECT_EQ(r.send("security.seal_log", dataArg({1, 2, 3})).code, 0);
    EXPECT_EQ(r.send("security.seal_log", dataArg({4, 5})).code, 0);
    ASSERT_EQ(r.sealed.size(), 2u);
    EXPECT_EQ(intField(r.sealed[0], "count"), 1);
    EXPECT_EQ(intField(r.sealed[1], "count"), 2);
    EXPECT_EQ(r.svc.logCount(), 2u);
}

TEST(SecurityService, SealLogBadArgsRejected) {
    Rig r;
    EXPECT_EQ(r.send("security.seal_log", Value(Value::Map{})).code, SecurityService::kBadArgs);
    EXPECT_EQ(r.send("security.seal_log", Value(Value::Map{{"data", Value(std::string("x"))}})).code,
              SecurityService::kBadArgs);
    EXPECT_EQ(r.send("security.seal_log", dataArg(std::vector<uint8_t>(SecurityService::kMaxLogRecord + 1))).code,
              SecurityService::kBadArgs);
    EXPECT_TRUE(r.sealed.empty());
    EXPECT_EQ(r.svc.logCount(), 0u);
}

TEST(SecurityService, ConfigSealIsT2AndEmits) {
    Rig r;
    EXPECT_FALSE(r.svc.configLocked());
    EXPECT_EQ(r.send("config.seal", Value(Value::Map{}), Tier::T2).code, 0);
    ASSERT_EQ(r.config.size(), 1u);
    const Value* locked = r.config[0].data.get("locked");
    ASSERT_TRUE(locked && locked->is<bool>());
    EXPECT_TRUE(locked->as<bool>());
    EXPECT_TRUE(r.svc.configLocked());
}

TEST(SecurityService, ConfigSealCannotBeLoweredBelowT2) {
    // Caller claims T1; the registered tier (T2) still applies. Local passes.
    Rig r;
    EXPECT_EQ(r.send("config.seal", Value(Value::Map{}), Tier::T1).code, 0);
    EXPECT_TRUE(r.svc.configLocked());
}

TEST(SecurityService, ConfigSealExternalRefused) {
    Rig r;
    EXPECT_EQ(r.send("config.seal", Value(Value::Map{}), Tier::T2, Source::External).code, 403);
    EXPECT_EQ(r.send("config.seal", Value(Value::Map{}), Tier::T1, Source::External).code, 403);
    EXPECT_FALSE(r.svc.configLocked());
    EXPECT_TRUE(r.config.empty());
}

TEST(SecurityService, TickDelegatesToBrokerWithoutCrashing) {
    Rig r;
    r.svc.tick(0);
    r.svc.tick(100000);
    EXPECT_FALSE(r.svc.broker().armed());
}
