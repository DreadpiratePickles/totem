#pragma once

// ferrum::Bus - the service bus: event pub/sub plus command dispatch.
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

#include "core/bus/command.hpp"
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

    using Handler = std::function<CommandResult(const Command&)>;

    // Registers the handler for `action`, replacing any previous one. `required` is the
    // tier the action demands; it is stored but not yet enforced (Phase 0 has no caller
    // identity, so there is nothing to check it against).
    void registerHandler(std::string action, Tier required, Handler handler);

    // Command arbiter, in this order:
    //   1. No handler for cmd.action        -> {404, null}; the tier is not consulted.
    //   2. cmd.tier == Tier::T3             -> {202, null}; the handler is NEVER invoked.
    //      Security invariant: a T3 command must not auto-execute. In Phase 0 the
    //      challenge is the end of the line (the physical confirmation that would
    //      complete it does not exist yet).
    //   3. Otherwise                        -> the handler's result.
    // Rate limiting (429) and HMAC/nonce verification arrive in a later phase.
    CommandResult dispatch(const Command& cmd);

private:
    struct Subscriber {
        SubscriptionId id;
        // Shared so a publish snapshot is cheap and keeps a callback alive even if
        // it unsubscribes itself while running.
        std::shared_ptr<const Callback> cb;
    };

    SubscriptionId next_id_ = 1;
    std::map<std::string, std::vector<Subscriber>> subs_;

    struct Registration {
        Tier required;
        Handler handler;
    };
    std::map<std::string, Registration> handlers_;
};

}  // namespace ferrum
