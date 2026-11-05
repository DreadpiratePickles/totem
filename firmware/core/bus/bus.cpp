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

    // T3 never auto-executes via plain dispatch: answer with a challenge. The confirmed path is
    // dispatchConfirmed() with a ConfirmTicket; a forged Source::Confirmed is NOT honored here.
    if (effective == Tier::T3) return {202, std::monostate{}};

    // Only a genuine on-device Local source runs a privileged (>= T2) action via plain dispatch.
    // External is refused, and a forged Source::Confirmed is not Local, so it is refused too.
    if (effective >= Tier::T2 && cmd.source != Source::Local) return {403, std::monostate{}};

    // Copy so the handler may re-entrantly (re)register handlers without destroying
    // the std::function it is running from.
    const Handler handler = it->second.handler;
    if (!handler) return {404, std::monostate{}};
    return handler(cmd);
}

CommandResult Bus::dispatchConfirmed(const Command& cmd, ConfirmTicket&& /*ticket*/) {
    // The ticket is the proof of a physical crown-hold confirmation (it exists only because
    // SecurityService minted it), so run the handler regardless of tier. The ticket is consumed
    // by value-move and cannot be reused. A missing handler is still 404.
    auto it = handlers_.find(cmd.action);
    if (it == handlers_.end()) return {404, std::monostate{}};
    const Handler handler = it->second.handler;
    if (!handler) return {404, std::monostate{}};
    return handler(cmd);
}

}  // namespace ferrum
