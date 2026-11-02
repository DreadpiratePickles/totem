#include "core/services/container.hpp"

#include <utility>

namespace totem {

void ServiceContainer::add(std::unique_ptr<Service> s) {
    services_.push_back(std::move(s));
}

void ServiceContainer::startAll(ServiceContext& ctx) {
    for (auto& s : services_) s->start(ctx);
}

}  // namespace totem
