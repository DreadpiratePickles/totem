#pragma once

// ferrum::Bus - the service bus. This file covers event pub/sub; request/response
// is added by a later task.
//
// Delivery is synchronous, on the publisher's stack, in subscription order.
// Single-threaded by design for Phase 0: there is no locking, so all calls must come
// from one thread.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/bus/event.hpp"

namespace ferrum {

// Monotonically increasing, starting at 1. 0 is never returned by subscribe().
using SubscriptionId = uint64_t;

class Bus {
public:
    using Callback = std::function<void(const Event&)>;

    // Registers cb for events published on exactly `topic`. Returns a non-zero id.
    SubscriptionId subscribe(std::string topic, Callback cb);

    // Removes a subscription. An unknown or already-removed id is a no-op.
    void unsubscribe(SubscriptionId id);

    // Delivers e to every current subscriber of e.topic. A topic with no subscribers
    // is a no-op. Callbacks may subscribe/unsubscribe re-entrantly: delivery runs over
    // a snapshot taken at the start of publish, so subscribers added during this
    // publish are not called for it.
    void publish(const Event& e);

private:
    struct Subscriber {
        SubscriptionId id;
        // Shared so a publish snapshot is cheap and keeps a callback alive even if
        // it unsubscribes itself while running.
        std::shared_ptr<const Callback> cb;
    };

    SubscriptionId next_id_ = 1;
    std::map<std::string, std::vector<Subscriber>> subs_;
};

}  // namespace ferrum
