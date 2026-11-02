#include <gtest/gtest.h>

#include "core/bus/value.hpp"
#include "core/security/confirmation.hpp"

using totem::security::ConfirmationBroker;
using totem::security::ConfirmResult;
using totem::security::Trust;

TEST(Broker, RequestNeedsUnlocked) {
    ConfirmationBroker b;
    auto tok = b.request("armory.wipe", ferrum::Value{}, Trust::Locked, 100);
    EXPECT_FALSE(tok.has_value());
    EXPECT_FALSE(b.armed());
    EXPECT_EQ(b.pending(), nullptr);
}

TEST(Broker, LocalPhysicalConfirmCommits) {
    ConfirmationBroker b;
    auto tok = b.request("armory.wipe", ferrum::Value{int64_t{7}}, Trust::Unlocked, 1000);
    ASSERT_TRUE(tok.has_value());
    EXPECT_NE(*tok, 0u);
    EXPECT_TRUE(b.armed());
    EXPECT_EQ(b.remainingMs(1000), ConfirmationBroker::kWindowMs);
    EXPECT_EQ(b.confirm(*tok, true, 5000), ConfirmResult::Committed);
    ASSERT_NE(b.pending(), nullptr);
    EXPECT_EQ(b.pending()->action, "armory.wipe");
    EXPECT_EQ(b.pending()->token, *tok);
    EXPECT_EQ(b.pending()->expiresAt, 1000 + ConfirmationBroker::kWindowMs);
    b.clear();
    EXPECT_EQ(b.pending(), nullptr);
    EXPECT_FALSE(b.armed());
}

TEST(Broker, ConfirmAtExactWindowEdgeCommits) {
    ConfirmationBroker b;
    auto tok = b.request("a", ferrum::Value{}, Trust::Unlocked, 0);
    ASSERT_TRUE(tok);
    EXPECT_EQ(b.confirm(*tok, true, ConfirmationBroker::kWindowMs), ConfirmResult::Committed);
}

TEST(Broker, WrongTokenBadToken) {
    ConfirmationBroker b;
    auto tok = b.request("a", ferrum::Value{}, Trust::Unlocked, 0);
    ASSERT_TRUE(tok);
    EXPECT_EQ(b.confirm(*tok + 1, true, 10), ConfirmResult::BadToken);
    EXPECT_TRUE(b.armed());  // still armed; a good token can still commit
    EXPECT_EQ(b.confirm(*tok, true, 20), ConfirmResult::Committed);
}

TEST(Broker, ExpiredAfterWindow) {
    ConfirmationBroker b;
    auto tok = b.request("a", ferrum::Value{}, Trust::Unlocked, 0);
    ASSERT_TRUE(tok);
    EXPECT_EQ(b.confirm(*tok, true, ConfirmationBroker::kWindowMs + 1), ConfirmResult::Expired);
    EXPECT_FALSE(b.armed());
    EXPECT_EQ(b.pending(), nullptr);
    // Once expired it cannot be revived.
    EXPECT_EQ(b.confirm(*tok, true, 5), ConfirmResult::NotArmed);
}

TEST(Broker, NotArmedWhenNoRequest) {
    ConfirmationBroker b;
    EXPECT_EQ(b.confirm(1, true, 0), ConfirmResult::NotArmed);
}

TEST(Broker, NonPhysicalRejected) {
    ConfirmationBroker b;
    auto tok = b.request("a", ferrum::Value{}, Trust::Unlocked, 0);
    ASSERT_TRUE(tok);
    EXPECT_EQ(b.confirm(*tok, false, 10), ConfirmResult::NotPhysical);
    // Not committed: the challenge stays armed, and only a later physical confirm
    // can commit it.
    EXPECT_TRUE(b.armed());
    EXPECT_EQ(b.confirm(*tok, true, 20), ConfirmResult::Committed);
}

TEST(Broker, NonPhysicalNeverCommitsEvenWithWrongOrExpired) {
    ConfirmationBroker b;
    auto tok = b.request("a", ferrum::Value{}, Trust::Unlocked, 0);
    ASSERT_TRUE(tok);
    EXPECT_NE(b.confirm(*tok + 1, false, 10), ConfirmResult::Committed);
    EXPECT_NE(b.confirm(*tok, false, ConfirmationBroker::kWindowMs + 5), ConfirmResult::Committed);
}

TEST(Broker, SecondRequestReplacesFirst) {
    ConfirmationBroker b;
    auto t1 = b.request("first", ferrum::Value{}, Trust::Unlocked, 0);
    auto t2 = b.request("second", ferrum::Value{}, Trust::Unlocked, 100);
    ASSERT_TRUE(t1);
    ASSERT_TRUE(t2);
    EXPECT_NE(*t1, *t2);
    EXPECT_EQ(b.confirm(*t1, true, 200), ConfirmResult::BadToken);
    EXPECT_EQ(b.confirm(*t2, true, 200), ConfirmResult::Committed);
    EXPECT_EQ(b.pending()->action, "second");
}

TEST(Broker, TokensNonZeroAndDifferPerChallenge) {
    ConfirmationBroker b;
    uint32_t prev = 0;
    for (int i = 0; i < 1000; ++i) {
        auto t = b.request("a", ferrum::Value{}, Trust::Unlocked, i);
        ASSERT_TRUE(t);
        EXPECT_NE(*t, 0u);
        EXPECT_NE(*t, prev);
        prev = *t;
    }
}

TEST(Broker, TickExpiresArmedChallenge) {
    ConfirmationBroker b;
    auto tok = b.request("a", ferrum::Value{}, Trust::Unlocked, 0);
    ASSERT_TRUE(tok);
    b.tick(ConfirmationBroker::kWindowMs);  // at the edge: still armed
    EXPECT_TRUE(b.armed());
    EXPECT_EQ(b.remainingMs(4000), ConfirmationBroker::kWindowMs - 4000);
    b.tick(ConfirmationBroker::kWindowMs + 1);
    EXPECT_FALSE(b.armed());
    EXPECT_EQ(b.pending(), nullptr);
    EXPECT_EQ(b.remainingMs(ConfirmationBroker::kWindowMs + 1), 0u);
}

TEST(Broker, RemainingZeroWhenNotArmedOrPastWindow) {
    ConfirmationBroker b;
    EXPECT_EQ(b.remainingMs(0), 0u);
    ASSERT_TRUE(b.request("a", ferrum::Value{}, Trust::Unlocked, 0));
    EXPECT_EQ(b.remainingMs(ConfirmationBroker::kWindowMs + 50), 0u);
}

TEST(Broker, SeedableTokensDeterministic) {
    ConfirmationBroker a(42), b(42);
    auto ta = a.request("x", ferrum::Value{}, Trust::Unlocked, 0);
    auto tb = b.request("x", ferrum::Value{}, Trust::Unlocked, 0);
    ASSERT_TRUE(ta);
    ASSERT_TRUE(tb);
    EXPECT_EQ(*ta, *tb);
}
