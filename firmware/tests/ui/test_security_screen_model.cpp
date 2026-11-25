// Model-binding test for totem::ui::SecurityScreenModel. onEvent folds the six security.* bus
// events -- the EXACT ferrum::Value::Map shapes SecurityService emits (see
// core/services/security_service.hpp) -- into one SecurityView. No LVGL / no display: keeps
// totem_tests LVGL-free.
#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/services/security_service.hpp"
#include "core/ui/security_screen_model.hpp"
#include "fixtures/seeded_entropy.hpp"

namespace {

using totem::ui::SecurityScreenModel;
using ferrum::Value;

Value i64(int64_t v) { return Value(v); }

// Payloads are byte-for-byte the Maps SecurityService::publish_ emits.
ferrum::Event trustEvent(int state) {
    return ferrum::Event{"security.trust", Value(Value::Map{{"state", i64(state)}})};
}
ferrum::Event challengeEvent(int64_t token, const std::string& action, int64_t ttlMs) {
    return ferrum::Event{"security.challenge", Value(Value::Map{{"token", i64(token)},
                                                                 {"action", Value(action)},
                                                                 {"ttlMs", i64(ttlMs)}})};
}
ferrum::Event committedEvent(const std::string& action) {
    return ferrum::Event{"security.committed", Value(Value::Map{{"action", Value(action)}})};
}
ferrum::Event rejectedEvent(int reason) {
    return ferrum::Event{"security.rejected", Value(Value::Map{{"reason", i64(reason)}})};
}
ferrum::Event configEvent(bool locked) {
    return ferrum::Event{"security.config", Value(Value::Map{{"locked", Value(locked)}})};
}
ferrum::Event sealedEvent(int count) {
    return ferrum::Event{"security.sealed", Value(Value::Map{{"count", i64(count)}})};
}

TEST(SecurityScreenModel, BuildsViewFromBusEvents) {
    SecurityScreenModel m;
    EXPECT_EQ(m.view().trust, 0);
    EXPECT_FALSE(m.view().challengeArmed);

    m.onEvent(trustEvent(1));
    m.onEvent(challengeEvent(7, "wellness.export", 5000));
    m.onEvent(configEvent(true));

    EXPECT_EQ(m.view().trust, 1);
    EXPECT_TRUE(m.view().challengeArmed);
    EXPECT_EQ(m.view().challengeAction, "wellness.export");
    EXPECT_EQ(m.view().ttlMs, 5000);
    EXPECT_EQ(m.view().challengeToken, 7);
    EXPECT_TRUE(m.view().configLocked);
}

// A reject whose reason leaves the broker still armed (BadToken=1, NotPhysical=4) must NOT disarm
// the card -- otherwise the UI desyncs from the service and a genuine Local confirm looks impossible.
TEST(SecurityScreenModel, RejectKeepsCardArmedWhenBrokerStaysArmed) {
    SecurityScreenModel m;
    m.onEvent(trustEvent(1));
    m.onEvent(challengeEvent(7, "wellness.export", 5000));
    ASSERT_TRUE(m.view().challengeArmed);

    m.onEvent(rejectedEvent(1));  // BadToken: broker still armed
    EXPECT_TRUE(m.view().challengeArmed);
    m.onEvent(rejectedEvent(4));  // NotPhysical: broker still armed
    EXPECT_TRUE(m.view().challengeArmed);

    m.onEvent(rejectedEvent(2));  // Expired: broker dropped it -> disarm
    EXPECT_FALSE(m.view().challengeArmed);
}

TEST(SecurityScreenModel, CommittedAndRejectedDisarmAndRecordResult) {
    SecurityScreenModel m;
    m.onEvent(trustEvent(1));
    m.onEvent(challengeEvent(1, "wellness.export", 5000));
    m.onEvent(committedEvent("wellness.export"));
    EXPECT_FALSE(m.view().challengeArmed);
    EXPECT_EQ(m.view().lastResult, "committed:wellness.export");

    m.onEvent(challengeEvent(2, "config.clear", 5000));
    m.onEvent(rejectedEvent(2));
    EXPECT_FALSE(m.view().challengeArmed);
    EXPECT_EQ(m.view().lastResult, "rejected:2");
    EXPECT_EQ(m.view().lastRejectReason, 2);
}

TEST(SecurityScreenModel, SealedCountAndRelockDisarms) {
    SecurityScreenModel m;
    m.onEvent(sealedEvent(3));
    EXPECT_EQ(m.view().sealedCount, 3);

    m.onEvent(trustEvent(1));
    m.onEvent(challengeEvent(1, "x.y", 5000));
    // The service clears an armed challenge on a lock transition without a separate event.
    m.onEvent(trustEvent(0));
    EXPECT_EQ(m.view().trust, 0);
    EXPECT_FALSE(m.view().challengeArmed);

    m.onEvent(configEvent(false));  // config.clear emits locked:false
    EXPECT_FALSE(m.view().configLocked);
}

TEST(SecurityScreenModel, MalformedEventsAreIgnored) {
    SecurityScreenModel m;
    m.onEvent(trustEvent(1));

    m.onEvent(ferrum::Event{"security.trust", Value(Value::Map{{"state", Value(true)}})});  // wrong type
    m.onEvent(ferrum::Event{"security.trust", Value(Value::Map{})});                         // missing key
    m.onEvent(ferrum::Event{"security.trust", Value(int64_t{0})});                           // non-map
    m.onEvent(ferrum::Event{"security.trust", Value(Value::Map{{"state", i64(7)}})});        // out of range
    m.onEvent(ferrum::Event{"security.challenge", Value(Value::Map{{"token", i64(1)}})});    // missing keys
    m.onEvent(ferrum::Event{"security.challenge", Value(Value::Map{{"token", i64(1)},
                                                                    {"action", Value(std::string())},
                                                                    {"ttlMs", i64(10)}})});  // empty action
    m.onEvent(ferrum::Event{"security.config", Value(Value::Map{{"locked", i64(1)}})});      // wrong type
    m.onEvent(ferrum::Event{"security.sealed", Value(Value::Map{{"count", i64(-1)}})});      // negative
    m.onEvent(ferrum::Event{"security.rejected", Value(Value::Map{{"reason", Value(std::string("x"))}})});
    m.onEvent(ferrum::Event{"security.unknown", Value(Value::Map{})});

    EXPECT_EQ(m.view().trust, 1);
    EXPECT_FALSE(m.view().challengeArmed);
    EXPECT_FALSE(m.view().configLocked);
    EXPECT_EQ(m.view().sealedCount, 0);
    EXPECT_TRUE(m.view().lastResult.empty());
}

// End-to-end against the REAL service: no hand-copied shapes can drift from what it emits.
TEST(SecurityScreenModel, ConsumesRealSecurityServiceEvents) {
    ferrum::Bus bus;
    totem::boards::SimBoard board;
    totem::ServiceContext ctx{bus, board};
    totem::fixtures::SeededEntropy entropy{1};
    totem::SecurityService svc{entropy, totem::fixtures::ownerPublic()};
    svc.start(ctx);
    bus.registerHandler("demo.privileged", ferrum::Tier::T3,
                        [](const ferrum::Command&) { return ferrum::CommandResult{0, {}}; });

    SecurityScreenModel m;
    for (const char* t : {"security.trust", "security.challenge", "security.committed",
                          "security.rejected", "security.config", "security.sealed"})
        bus.subscribe(t, [&](const ferrum::Event& e) { m.onEvent(e); });

    uint32_t nonce = 1;
    auto send = [&](const std::string& a, Value args, ferrum::Tier tier = ferrum::Tier::T1) {
        return bus.dispatch(ferrum::Command{a, std::move(args), tier, nonce++, ferrum::Source::Local});
    };

    send("security.wrist", Value(Value::Map{{"present", Value(true)}}));
    EXPECT_EQ(m.view().trust, 1);

    send("security.request", Value(Value::Map{{"action", Value(std::string("demo.privileged"))}}));
    ASSERT_TRUE(m.view().challengeArmed);
    EXPECT_EQ(m.view().challengeAction, "demo.privileged");
    EXPECT_GT(m.view().ttlMs, 0);

    EXPECT_EQ(send("security.confirm", Value(Value::Map{{"token", i64(m.view().challengeToken)}})).code, 0);
    EXPECT_FALSE(m.view().challengeArmed);
    EXPECT_EQ(m.view().lastResult, "committed:demo.privileged");

    send("config.seal", Value(Value::Map{}), ferrum::Tier::T2);
    EXPECT_TRUE(m.view().configLocked);

    send("security.seal_log", Value(Value::Map{{"data", Value(Value::Bytes{1, 2, 3})}}));
    EXPECT_EQ(m.view().sealedCount, 1);

    send("security.wrist", Value(Value::Map{{"present", Value(false)}}));
    EXPECT_EQ(m.view().trust, 0);
    send("security.request", Value(Value::Map{{"action", Value(std::string("demo.privileged"))}}));
    EXPECT_EQ(m.view().lastResult, "rejected:5");  // ConfirmResult::Locked
}

}  // namespace
