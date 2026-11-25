#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/services/security_service.hpp"
#include "fixtures/seeded_entropy.hpp"

// KEYSTONE: a T3 action executes ONLY via security.request -> a Local security.confirm within the
// window -> a Source::Confirmed re-dispatch. Everything else leaves the side effect untouched.
namespace {
using namespace totem;
using ferrum::Command;
using ferrum::Source;
using ferrum::Tier;
using ferrum::Value;
using security::ConfirmResult;

struct Rig {
    ferrum::Bus bus;
    boards::SimBoard board;
    ServiceContext ctx{bus, board};
    totem::fixtures::SeededEntropy entropy{1};
    SecurityService svc{entropy, totem::fixtures::ownerPublic()};
    int privilegedRuns = 0;                 // side-effect probe for the T3 test action
    int privilegedConfirmedRuns = 0;        // ...runs that arrived as Source::Confirmed
    int64_t lastArg = -1;                   // arg the handler saw (proves args survive the latch)
    std::vector<ferrum::Event> challenge, committed, rejected, trust;
    uint32_t nonce = 1;

    Rig() {
        svc.start(ctx);
        // Models wellness.export / armory.self_test / mesh.identity.reset.
        bus.registerHandler("demo.privileged", Tier::T3, [this](const Command& c) {
            ++privilegedRuns;
            if (c.source == Source::Confirmed) ++privilegedConfirmedRuns;
            if (const Value* v = c.args.get("n"); v && v->is<int64_t>()) lastArg = v->as<int64_t>();
            return ferrum::CommandResult{0, {}};
        });
        bus.subscribe("security.challenge", [this](const ferrum::Event& e) { challenge.push_back(e); });
        bus.subscribe("security.committed", [this](const ferrum::Event& e) { committed.push_back(e); });
        bus.subscribe("security.rejected", [this](const ferrum::Event& e) { rejected.push_back(e); });
        bus.subscribe("security.trust", [this](const ferrum::Event& e) { trust.push_back(e); });
    }

    ferrum::CommandResult send(const std::string& action, Value args, Source src = Source::Local,
                               Tier tier = Tier::T1) {
        return bus.dispatch(Command{action, std::move(args), tier, nonce++, src});
    }
    void wrist(bool present, Source src = Source::Local) {
        send("security.wrist", Value(Value::Map{{"present", Value(present)}}), src);
    }
    ferrum::CommandResult request(const std::string& action, Value::Map args = {}) {
        return send("security.request",
                    Value(Value::Map{{"action", Value(action)}, {"args", Value(std::move(args))}}));
    }
    ferrum::CommandResult confirm(int64_t token, Source src = Source::Local) {
        return send("security.confirm", Value(Value::Map{{"token", Value(token)}}), src);
    }
    int64_t lastToken() const {
        return challenge.back().data.get("token")->as<int64_t>();
    }
    int64_t lastRejectReason() const {
        return rejected.back().data.get("reason")->as<int64_t>();
    }
    uint64_t now() { return board.clock().now_ms(); }
};

constexpr int64_t R(ConfirmResult r) { return static_cast<int64_t>(r); }

}  // namespace

TEST(SecurityLatch, RequestThenLocalConfirmExecutesT3) {
    Rig r;
    r.wrist(true);
    EXPECT_EQ(r.request("demo.privileged", {{"n", Value(int64_t{7})}}).code, 0);
    ASSERT_EQ(r.challenge.size(), 1u);
    EXPECT_EQ(r.challenge[0].data.get("action")->as<std::string>(), "demo.privileged");
    const int64_t ttl = r.challenge[0].data.get("ttlMs")->as<int64_t>();
    EXPECT_GT(ttl, 0);
    EXPECT_LE(ttl, static_cast<int64_t>(security::ConfirmationBroker::kWindowMs));
    EXPECT_EQ(r.privilegedRuns, 0);  // arming alone runs nothing

    EXPECT_EQ(r.confirm(r.lastToken()).code, 0);
    EXPECT_EQ(r.privilegedRuns, 1);
    EXPECT_EQ(r.privilegedConfirmedRuns, 1);  // it arrived as Source::Confirmed
    EXPECT_EQ(r.lastArg, 7);                  // args survived the latch intact
    ASSERT_EQ(r.committed.size(), 1u);
    EXPECT_EQ(r.committed[0].data.get("action")->as<std::string>(), "demo.privileged");
    EXPECT_TRUE(r.rejected.empty());
    EXPECT_FALSE(r.svc.broker().armed());  // cleared after commit
}

TEST(SecurityLatch, ExternalConfirmNeverExecutes) {
    Rig r;
    r.wrist(true);
    r.request("demo.privileged");
    ASSERT_EQ(r.challenge.size(), 1u);
    const auto res = r.confirm(r.lastToken(), Source::External);
    EXPECT_EQ(res.code, SecurityService::kRejected);
    ASSERT_EQ(r.rejected.size(), 1u);
    EXPECT_EQ(r.lastRejectReason(), R(ConfirmResult::NotPhysical));
    EXPECT_EQ(r.privilegedRuns, 0);
    EXPECT_TRUE(r.committed.empty());
    // The challenge is still armed and a genuine Local confirm can still commit it.
    EXPECT_TRUE(r.svc.broker().armed());
}

TEST(SecurityLatch, ExternalRequestRejected) {
    Rig r;
    r.wrist(true);  // Unlocked
    const auto res = r.send("security.request",
                            Value(Value::Map{{"action", Value(std::string("demo.privileged"))},
                                             {"args", Value(Value::Map{})}}),
                            Source::External);
    EXPECT_EQ(res.code, SecurityService::kRejected);
    EXPECT_TRUE(r.challenge.empty());        // an external caller cannot arm a challenge
    EXPECT_FALSE(r.svc.broker().armed());
}

TEST(SecurityLatch, PhysicalFlagInArgsIsIgnored) {
    // A bus payload can never assert a physical press: extra "physical"/"isLocalPhysical" keys
    // on an External confirm change nothing.
    Rig r;
    r.wrist(true);
    r.request("demo.privileged");
    Value args(Value::Map{{"token", Value(r.lastToken())},
                          {"physical", Value(true)},
                          {"isLocalPhysical", Value(true)}});
    EXPECT_EQ(r.send("security.confirm", args, Source::External).code, SecurityService::kRejected);
    EXPECT_EQ(r.privilegedRuns, 0);
    EXPECT_EQ(r.lastRejectReason(), R(ConfirmResult::NotPhysical));
}

TEST(SecurityLatch, ConfirmedSourceCannotConfirm) {
    // Only Local is physical; a Confirmed-sourced security.confirm is refused too.
    Rig r;
    r.wrist(true);
    r.request("demo.privileged");
    EXPECT_EQ(r.confirm(r.lastToken(), Source::Confirmed).code, SecurityService::kRejected);
    EXPECT_EQ(r.privilegedRuns, 0);
}

TEST(SecurityLatch, TimeoutNeverExecutes) {
    Rig r;
    r.wrist(true);
    r.request("demo.privileged");
    const int64_t tok = r.lastToken();
    r.svc.tick(r.now() + security::ConfirmationBroker::kWindowMs + 1);  // past the window
    // tick emitted Expired exactly once and disarmed the broker.
    ASSERT_EQ(r.rejected.size(), 1u);
    EXPECT_EQ(r.lastRejectReason(), R(ConfirmResult::Expired));
    EXPECT_FALSE(r.svc.broker().armed());

    // Confirming the expired token is rejected {expired} and never executes.
    EXPECT_EQ(r.confirm(tok).code, SecurityService::kRejected);
    ASSERT_EQ(r.rejected.size(), 2u);
    EXPECT_EQ(r.lastRejectReason(), R(ConfirmResult::Expired));
    EXPECT_EQ(r.privilegedRuns, 0);
    EXPECT_TRUE(r.committed.empty());
}

TEST(SecurityLatch, TickWithinWindowKeepsChallengeAndEmitsNothing) {
    Rig r;
    r.wrist(true);
    r.request("demo.privileged");
    r.svc.tick(r.now());
    r.svc.tick(r.now());
    EXPECT_TRUE(r.svc.broker().armed());
    EXPECT_TRUE(r.rejected.empty());
}

TEST(SecurityLatch, ExpiredEmittedOnlyOnce) {
    Rig r;
    r.wrist(true);
    r.request("demo.privileged");
    const uint64_t late = r.now() + security::ConfirmationBroker::kWindowMs + 1;
    r.svc.tick(late);
    r.svc.tick(late + 1000);
    r.svc.tick(late + 2000);
    EXPECT_EQ(r.rejected.size(), 1u);
}

TEST(SecurityLatch, LockedCannotArm) {
    Rig r;  // never on-wrist: Locked
    EXPECT_EQ(r.request("demo.privileged").code, SecurityService::kRejected);
    EXPECT_TRUE(r.challenge.empty());
    ASSERT_EQ(r.rejected.size(), 1u);
    EXPECT_EQ(r.lastRejectReason(), R(ConfirmResult::Locked));
    EXPECT_FALSE(r.svc.broker().armed());
    EXPECT_EQ(r.privilegedRuns, 0);
}

TEST(SecurityLatch, ConfigClearRunsOnlyViaLatch) {
    Rig r;
    r.wrist(true);
    r.send("config.seal", Value(Value::Map{}), Source::Local, Tier::T2);
    ASSERT_TRUE(r.svc.configLocked());

    // Direct dispatch of the T3 config.clear (any source) is only a challenge: 202, still sealed.
    EXPECT_EQ(r.send("config.clear", Value(Value::Map{}), Source::Local, Tier::T3).code, 202);
    EXPECT_EQ(r.send("config.clear", Value(Value::Map{}), Source::External, Tier::T3).code, 202);
    EXPECT_TRUE(r.svc.configLocked());

    // Through the latch it clears.
    EXPECT_EQ(r.request("config.clear").code, 0);
    EXPECT_TRUE(r.svc.configLocked());  // arming alone does not clear
    EXPECT_EQ(r.confirm(r.lastToken()).code, 0);
    EXPECT_FALSE(r.svc.configLocked());
    ASSERT_EQ(r.committed.size(), 1u);
    EXPECT_EQ(r.committed[0].data.get("action")->as<std::string>(), "config.clear");
}

TEST(SecurityLatch, ConfigClearExternalConfirmLeavesSealed) {
    Rig r;
    r.wrist(true);
    r.send("config.seal", Value(Value::Map{}), Source::Local, Tier::T2);
    r.request("config.clear");
    r.confirm(r.lastToken(), Source::External);
    EXPECT_TRUE(r.svc.configLocked());
}

TEST(SecurityLatch, DirectT3StillChallenges) {
    Rig r;
    r.wrist(true);
    EXPECT_EQ(r.send("demo.privileged", Value(Value::Map{}), Source::Local, Tier::T3).code, 202);
    EXPECT_EQ(r.send("demo.privileged", Value(Value::Map{}), Source::External, Tier::T3).code, 202);
    EXPECT_EQ(r.privilegedRuns, 0);
}

TEST(SecurityLatch, RemovedBetweenRequestAndConfirmRejected) {
    Rig r;
    r.wrist(true);
    r.request("demo.privileged");
    const int64_t tok = r.lastToken();
    r.wrist(false);  // watch taken off
    EXPECT_EQ(r.confirm(tok).code, SecurityService::kRejected);
    EXPECT_EQ(r.privilegedRuns, 0);
    EXPECT_TRUE(r.committed.empty());
    ASSERT_FALSE(r.rejected.empty());
    EXPECT_EQ(r.lastRejectReason(), R(ConfirmResult::Locked));
}

TEST(SecurityLatch, RelockClearsArmedChallenge) {
    // Lock transition clears the broker: re-donning the watch must not resurrect the challenge.
    Rig r;
    r.wrist(true);
    r.request("demo.privileged");
    const int64_t tok = r.lastToken();
    ASSERT_TRUE(r.svc.broker().armed());
    r.wrist(false);
    EXPECT_FALSE(r.svc.broker().armed());
    r.wrist(true);
    EXPECT_EQ(r.confirm(tok).code, SecurityService::kRejected);
    EXPECT_EQ(r.lastRejectReason(), R(ConfirmResult::NotArmed));
    EXPECT_EQ(r.privilegedRuns, 0);
}

TEST(SecurityLatch, DoubleConfirmCommitsOnce) {
    Rig r;
    r.wrist(true);
    r.request("demo.privileged");
    const int64_t tok = r.lastToken();
    EXPECT_EQ(r.confirm(tok).code, 0);
    EXPECT_EQ(r.privilegedRuns, 1);

    EXPECT_EQ(r.confirm(tok).code, SecurityService::kRejected);  // challenge was cleared
    EXPECT_EQ(r.privilegedRuns, 1);                              // not committed again
    EXPECT_EQ(r.committed.size(), 1u);
    EXPECT_EQ(r.lastRejectReason(), R(ConfirmResult::NotArmed));
}

TEST(SecurityLatch, WrongTokenRejectedAndStaysArmed) {
    Rig r;
    r.wrist(true);
    r.request("demo.privileged");
    const int64_t tok = r.lastToken();
    EXPECT_EQ(r.confirm(tok ^ 1).code, SecurityService::kRejected);
    EXPECT_EQ(r.lastRejectReason(), R(ConfirmResult::BadToken));
    EXPECT_EQ(r.privilegedRuns, 0);
    EXPECT_EQ(r.confirm(tok).code, 0);  // the right token still works
    EXPECT_EQ(r.privilegedRuns, 1);
}

TEST(SecurityLatch, ConfirmWithoutRequestIsNotArmed) {
    Rig r;
    r.wrist(true);
    EXPECT_EQ(r.confirm(12345).code, SecurityService::kRejected);
    EXPECT_EQ(r.lastRejectReason(), R(ConfirmResult::NotArmed));
    EXPECT_EQ(r.privilegedRuns, 0);
}

TEST(SecurityLatch, CancelDisarms) {
    Rig r;
    r.wrist(true);
    r.request("demo.privileged");
    const int64_t tok = r.lastToken();
    EXPECT_EQ(r.send("security.cancel", Value(Value::Map{})).code, 0);
    EXPECT_FALSE(r.svc.broker().armed());
    EXPECT_EQ(r.confirm(tok).code, SecurityService::kRejected);
    EXPECT_EQ(r.privilegedRuns, 0);
}

TEST(SecurityLatch, SecondRequestSupersedesFirst) {
    Rig r;
    r.wrist(true);
    r.request("demo.privileged");
    const int64_t first = r.lastToken();
    r.request("demo.privileged");
    const int64_t second = r.lastToken();
    ASSERT_NE(first, second);
    EXPECT_EQ(r.confirm(first).code, SecurityService::kRejected);
    EXPECT_EQ(r.privilegedRuns, 0);
    EXPECT_EQ(r.confirm(second).code, 0);
    EXPECT_EQ(r.privilegedRuns, 1);
}

TEST(SecurityLatch, ExternalWristIgnored) {
    Rig r;
    r.wrist(true, Source::External);
    EXPECT_EQ(r.svc.trust(), security::Trust::Locked);
    EXPECT_TRUE(r.trust.empty());  // no security.trust unlock event
    EXPECT_EQ(r.send("security.wrist", Value(Value::Map{{"present", Value(true)}}), Source::External).code,
              SecurityService::kRejected);
    EXPECT_EQ(r.request("demo.privileged").code, SecurityService::kRejected);
    EXPECT_EQ(r.lastRejectReason(), R(ConfirmResult::Locked));
    EXPECT_TRUE(r.challenge.empty());
}

TEST(SecurityLatch, ExternalWristCannotRelockOrUnlockMidFlight) {
    Rig r;
    r.wrist(true);
    r.request("demo.privileged");
    r.wrist(false, Source::External);  // ignored: still Unlocked, still armed
    EXPECT_EQ(r.svc.trust(), security::Trust::Unlocked);
    EXPECT_TRUE(r.svc.broker().armed());
}

TEST(SecurityLatch, RequestBadArgsRejected) {
    Rig r;
    r.wrist(true);
    EXPECT_EQ(r.send("security.request", Value(Value::Map{})).code, SecurityService::kBadArgs);
    EXPECT_EQ(r.send("security.request", Value(Value::Map{{"action", Value(int64_t{1})}})).code,
              SecurityService::kBadArgs);
    EXPECT_EQ(r.send("security.request", Value(Value::Map{{"action", Value(std::string())}})).code,
              SecurityService::kBadArgs);
    EXPECT_EQ(r.send("security.request",
                     Value(Value::Map{{"action", Value("demo.privileged")}, {"args", Value(int64_t{1})}}))
                  .code,
              SecurityService::kBadArgs);
    EXPECT_EQ(r.send("security.confirm", Value(Value::Map{})).code, SecurityService::kBadArgs);
    EXPECT_EQ(r.send("security.confirm", Value(Value::Map{{"token", Value("x")}})).code,
              SecurityService::kBadArgs);
    EXPECT_TRUE(r.challenge.empty());
    EXPECT_EQ(r.privilegedRuns, 0);
}

TEST(SecurityLatch, CommittedUnknownActionReportsDispatchFailed) {
    // A challenge for an action nobody handles commits at the broker but the re-dispatch 404s:
    // no security.committed is emitted and the failure is surfaced.
    Rig r;
    r.wrist(true);
    r.request("nope.unknown");
    const auto res = r.confirm(r.lastToken());
    EXPECT_EQ(res.code, 404);
    EXPECT_TRUE(r.committed.empty());
    EXPECT_EQ(r.lastRejectReason(), SecurityService::kReasonDispatchFailed);
    EXPECT_FALSE(r.svc.broker().armed());
}

TEST(SecurityLatch, ExternalCancelCannotDisarmAChallenge) {
    Rig r;
    r.send("security.wrist", Value(Value::Map{{"present", Value(true)}}));
    ASSERT_EQ(r.request("demo.privileged").code, 0);
    EXPECT_EQ(r.send("security.cancel", Value(Value::Map{}), Source::External).code,
              SecurityService::kRejected);
    EXPECT_TRUE(r.svc.broker().armed());
    EXPECT_EQ(r.confirm(r.lastToken()).code, 0);
}
