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
    // minimum tier the action demands; dispatch enforces it via the effective tier
    // (the stricter of the caller's claimed tier and `required`).
    void registerHandler(std::string action, Tier required, Handler handler);

    // Command arbiter, in this order:
    //   1. No handler for cmd.action        -> {404, null}; the tier is not consulted.
    //   2. effective tier = max(cmd.tier, registered required), by enum value.
    //   3. effective tier == T3 and cmd.source != Confirmed
    //                                       -> {202, null}; the handler is NEVER invoked.
    //      Security invariant: a T3 command must not auto-execute (challenge only).
    //      Only cmd.source == Confirmed (minted by the SecurityService after a physical
    //      crown-hold confirmation) proceeds past this step.
    //   4. cmd.source == External and effective tier >= T2
    //                                       -> {403, null}; the handler is NEVER invoked.
    //      Security invariant: an externally-sourced command can never run a privileged
    //      action.
    //   5. Otherwise                        -> the handler's result.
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
