#include <gtest/gtest.h>

#include "core/bus/bus.hpp"
#include "core/bus/event.hpp"

TEST(BusEvents, DeliversToMatchingSubscribers) {
    ferrum::Bus bus; int calls = 0; ferrum::Value seen;
    bus.subscribe("hr", [&](const ferrum::Event& e){ calls++; seen = e.data; });
    bus.publish({"hr", int64_t{72}});
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(seen.as<int64_t>(), 72);
}
TEST(BusEvents, PublishWithNoSubscribersIsNoOp) {
    ferrum::Bus bus;
    EXPECT_NO_THROW(bus.publish({"nobody", std::monostate{}}));
}
TEST(BusEvents, UnsubscribeStopsDelivery) {
    ferrum::Bus bus; int calls = 0;
    auto id = bus.subscribe("t", [&](auto&){ calls++; });
    bus.unsubscribe(id);
    bus.publish({"t", std::monostate{}});
    EXPECT_EQ(calls, 0);
}

// Beyond the brief's three required tests: pin the re-entrancy / ordering guarantees.
TEST(BusEvents, DeliversInSubscriptionOrder) {
    ferrum::Bus bus; std::string order;
    bus.subscribe("t", [&](const ferrum::Event&){ order += 'a'; });
    bus.subscribe("t", [&](const ferrum::Event&){ order += 'b'; });
    bus.publish({"t", std::monostate{}});
    EXPECT_EQ(order, "ab");
}
TEST(BusEvents, CallbackMayMutateSubscriptionsDuringPublish) {
    ferrum::Bus bus; int first = 0, added = 0;
    ferrum::SubscriptionId self = 0;
    self = bus.subscribe("t", [&](const ferrum::Event&){
        first++;
        bus.unsubscribe(self);                                          // unsubscribe self
        bus.subscribe("t", [&](const ferrum::Event&){ added++; });      // subscribe new
    });
    bus.publish({"t", std::monostate{}});
    EXPECT_EQ(first, 1);
    EXPECT_EQ(added, 0);  // not delivered during the publish that added it
    bus.publish({"t", std::monostate{}});
    EXPECT_EQ(first, 1);  // self-unsubscribed
    EXPECT_EQ(added, 1);
}
TEST(BusEvents, UnsubscribeUnknownIdIsNoOp) {
    ferrum::Bus bus;
    EXPECT_NO_THROW(bus.unsubscribe(12345));
    auto id = bus.subscribe("t", [&](const ferrum::Event&){});
    EXPECT_NE(id, 0u);
    bus.unsubscribe(id);
    EXPECT_NO_THROW(bus.unsubscribe(id));  // stale
}
