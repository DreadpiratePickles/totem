#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/services/security_service.hpp"
#include "fixtures/seeded_entropy.hpp"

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
    totem::fixtures::SeededEntropy entropy{1};
    SecurityService svc{entropy, totem::fixtures::ownerPublic()};
    std::vector<ferrum::Event> trust, sealed, config, rejected;
    uint32_t nonce = 1;

    Rig() {
        svc.start(ctx);
        bus.subscribe("security.trust", [this](const ferrum::Event& e) { trust.push_back(e); });
        bus.subscribe("security.sealed", [this](const ferrum::Event& e) { sealed.push_back(e); });
        bus.subscribe("security.config", [this](const ferrum::Event& e) { config.push_back(e); });
        bus.subscribe("security.rejected",
                      [this](const ferrum::Event& e) { rejected.push_back(e); });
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
Value credArg(uint8_t fill) {
    return Value(Value::Map{{"credential", Value(std::vector<uint8_t>(32, fill))}});
}

}  // namespace

TEST(SecurityService, NameIsSecurity) {
    totem::fixtures::SeededEntropy entropy{1};
    SecurityService svc{entropy, totem::fixtures::ownerPublic()};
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

// ---- Re-authentication (defeats "on-wrist == owner") ----------------------------------------

TEST(SecurityService, EnrollThenPresenceDoesNotUnlock) {
    Rig r;
    EXPECT_EQ(r.send("security.enroll", credArg(0x42), Tier::T2).code, 0);
    EXPECT_EQ(r.send("security.wrist", wristArg(true)).code, 0);
    EXPECT_EQ(r.svc.trust(), security::Trust::Locked);  // enrolled: presence no longer unlocks
    EXPECT_TRUE(r.trust.empty());                       // no trust transition emitted
}

TEST(SecurityService, EnrollWristAuthenticateUnlocks) {
    Rig r;
    EXPECT_EQ(r.send("security.enroll", credArg(0x42), Tier::T2).code, 0);
    EXPECT_EQ(r.send("security.wrist", wristArg(true)).code, 0);
    EXPECT_EQ(r.send("security.authenticate", credArg(0x42)).code, 0);
    EXPECT_EQ(r.svc.trust(), security::Trust::Unlocked);
    ASSERT_EQ(r.trust.size(), 1u);
    EXPECT_EQ(intField(r.trust[0], "state"), 1);
}

TEST(SecurityService, AuthenticateWrongCredentialRejected) {
    Rig r;
    EXPECT_EQ(r.send("security.enroll", credArg(0x42), Tier::T2).code, 0);
    EXPECT_EQ(r.send("security.wrist", wristArg(true)).code, 0);
    EXPECT_EQ(r.send("security.authenticate", credArg(0x43)).code, SecurityService::kRejected);
    EXPECT_EQ(r.svc.trust(), security::Trust::Locked);
    ASSERT_EQ(r.rejected.size(), 1u);
    EXPECT_EQ(intField(r.rejected[0], "reason"), SecurityService::kReasonAuthBadCredential);
}

TEST(SecurityService, AuthenticateExternalRejected) {
    Rig r;
    EXPECT_EQ(r.send("security.enroll", credArg(0x42), Tier::T2).code, 0);
    EXPECT_EQ(r.send("security.wrist", wristArg(true)).code, 0);
    EXPECT_EQ(r.send("security.authenticate", credArg(0x42), Tier::T1, Source::External).code,
              SecurityService::kRejected);
    EXPECT_EQ(r.svc.trust(), security::Trust::Locked);
}

TEST(SecurityService, EnrollBadArgsRejected) {
    Rig r;
    EXPECT_EQ(r.send("security.enroll", Value(Value::Map{}), Tier::T2).code,
              SecurityService::kBadArgs);
    EXPECT_EQ(r.send("security.enroll",
                     Value(Value::Map{{"credential", Value(std::vector<uint8_t>(16, 0x42))}}),
                     Tier::T2)
                  .code,
              SecurityService::kBadArgs);
}

TEST(SecurityService, EnrollExternalRejected) {
    Rig r;
    EXPECT_EQ(r.send("security.enroll", credArg(0x42), Tier::T2, Source::External).code,
              SecurityService::kRejected);
}

TEST(SecurityService, EnrollWhileUnlockedRelocksAndEmits) {
    Rig r;
    EXPECT_EQ(r.send("security.wrist", wristArg(true)).code, 0);  // unenrolled -> unlocked
    ASSERT_EQ(r.trust.size(), 1u);
    EXPECT_EQ(r.send("security.enroll", credArg(0x42), Tier::T2).code, 0);  // relocks
    EXPECT_EQ(r.svc.trust(), security::Trust::Locked);
    ASSERT_EQ(r.trust.size(), 2u);
    EXPECT_EQ(intField(r.trust[1], "state"), 0);
}

TEST(SecurityService, SealLogIsLocalOnly) {
    Rig r;
    EXPECT_EQ(r.send("security.seal_log", dataArg({1}), Tier::T1, Source::External).code,
              SecurityService::kRejected);
    EXPECT_EQ(r.send("security.seal_log", dataArg({1}), Tier::T1, Source::Confirmed).code,
              SecurityService::kRejected);
    EXPECT_EQ(r.svc.logCount(), 0u);
    EXPECT_TRUE(r.sealed.empty());
}

TEST(SecurityService, SealLogIsBounded) {
    Rig r;
    const std::vector<uint8_t> big(SecurityService::kMaxLogRecord, 7);
    int code = 0;
    int accepted = 0;
    for (int i = 0; i < 1000 && code == 0; ++i) {
        code = r.send("security.seal_log", dataArg(big)).code;
        if (code == 0) ++accepted;
    }
    EXPECT_EQ(code, SecurityService::kLogFull);
    EXPECT_EQ(r.svc.logCount(), static_cast<size_t>(accepted));
    EXPECT_EQ(r.sealed.size(), static_cast<size_t>(accepted));
}

TEST(SecurityService, SealLogNeedsAnOwnerKeyAndEntropy) {
    const auto codeOf = [](totem::crypto::IEntropy& e, std::optional<totem::crypto::Key32> pub) {
        ferrum::Bus bus;
        boards::SimBoard board;
        ServiceContext ctx{bus, board};
        SecurityService svc{e, pub};
        svc.start(ctx);
        const int code =
            bus.dispatch(Command{"security.seal_log", dataArg({1}), Tier::T1, 1, Source::Local}).code;
        EXPECT_EQ(svc.logCount(), 0u);
        return code;
    };
    totem::fixtures::SeededEntropy ok{1};
    totem::fixtures::FailingEntropy dead;
    EXPECT_EQ(codeOf(ok, std::nullopt), SecurityService::kNotProvisioned);
    EXPECT_EQ(codeOf(ok, totem::crypto::Key32{}), SecurityService::kSealFailed);  // low-order key
    EXPECT_EQ(codeOf(dead, totem::fixtures::ownerPublic()), SecurityService::kSealFailed);
}

TEST(SecurityService, ReEnrollWhileLockedIsRefused) {
    Rig r;
    EXPECT_EQ(r.send("security.enroll", credArg(0x42), Tier::T2).code, 0);
    EXPECT_EQ(r.send("security.wrist", wristArg(true)).code, 0);
    EXPECT_EQ(r.send("security.enroll", credArg(0x43), Tier::T2).code, SecurityService::kRejected);
    EXPECT_EQ(r.send("security.authenticate", credArg(0x43)).code, SecurityService::kRejected);
    EXPECT_EQ(r.send("security.authenticate", credArg(0x42)).code, 0);
    EXPECT_EQ(r.send("security.enroll", credArg(0x43), Tier::T2).code, 0);
}
