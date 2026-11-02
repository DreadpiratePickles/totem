#pragma once
#include <cstddef>
#include <memory>
#include <vector>

#include "core/services/service.hpp"

namespace totem {

// Owns services; starts them in insertion order. No lifecycle beyond start (YAGNI).
class ServiceContainer {
public:
    void add(std::unique_ptr<Service> s);
    void startAll(ServiceContext& ctx);
    size_t size() const { return services_.size(); }

private:
    std::vector<std::unique_ptr<Service>> services_;
};

}  // namespace totem
