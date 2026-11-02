#pragma once

// ferrum::Event - a topic plus a Value payload, the unit of pub/sub on the service bus.

#include <string>

#include "core/bus/value.hpp"

namespace ferrum {

struct Event {
    std::string topic;
    Value data;
};

}  // namespace ferrum
