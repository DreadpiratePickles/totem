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

}  // namespace ferrum
