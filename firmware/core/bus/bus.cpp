#include "core/bus/bus.hpp"

#include <algorithm>
#include <utility>

namespace ferrum {

SubscriptionId Bus::subscribe(std::string topic, Callback cb) {
    const SubscriptionId id = next_id_++;
    subs_[std::move(topic)].push_back(
        Subscriber{id, std::make_shared<const Callback>(std::move(cb))});
    return id;
}

void Bus::unsubscribe(SubscriptionId id) {
    for (auto it = subs_.begin(); it != subs_.end(); ++it) {
        auto& list = it->second;
        auto found = std::find_if(list.begin(), list.end(),
                                  [id](const Subscriber& s) { return s.id == id; });
        if (found == list.end()) continue;
        list.erase(found);
        if (list.empty()) subs_.erase(it);
        return;  // ids are unique
    }
}

void Bus::publish(const Event& e) {
    auto it = subs_.find(e.topic);
    if (it == subs_.end()) return;

    // Snapshot: callbacks may mutate subs_ (and invalidate `it`) while we deliver.
    const std::vector<Subscriber> snapshot = it->second;
    for (const Subscriber& s : snapshot) {
        if (*s.cb) (*s.cb)(e);
    }
}

void Bus::registerHandler(std::string action, Tier required, Handler handler) {
    handlers_.insert_or_assign(std::move(action), Registration{required, std::move(handler)});
}

CommandResult Bus::dispatch(const Command& cmd) {
    auto it = handlers_.find(cmd.action);
    if (it == handlers_.end()) return {404, std::monostate{}};

    // Effective tier: the stricter of what the caller claims and what the action
    // registered. A caller can never lower the requirement by underclaiming.
    const Tier effective = std::max(cmd.tier, it->second.required);

    // T3 never auto-executes: answer with a challenge before the handler can run, unless
    // the command was physically confirmed (Source::Confirmed), which falls through.
    if (effective == Tier::T3) {
        if (cmd.source == Source::Confirmed) {
            // physically confirmed: fall through to run the handler below
        } else {
            return {202, std::monostate{}};  // challenge required (Local/External)
        }
    }

    // Externally-sourced commands can never run a privileged (>= T2) action.
    if (cmd.source == Source::External && effective >= Tier::T2) return {403, std::monostate{}};

    // Copy so the handler may re-entrantly (re)register handlers without destroying
    // the std::function it is running from.
    const Handler handler = it->second.handler;
    if (!handler) return {404, std::monostate{}};
    return handler(cmd);
}

}  // namespace ferrum
