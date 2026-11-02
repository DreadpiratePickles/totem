#pragma once
// Service base + the context every service is started with.
// Services never call each other directly; the only wiring is the bus and the board.
#include "core/bus/bus.hpp"
#include "core/hal/hal.hpp"

namespace totem {

// Plain aggregate of references. Owns nothing.
struct ServiceContext {
    ferrum::Bus& bus;
    hal::IBoard& board;
};

class Service {
public:
    // Stable identifier (string must outlive the service).
    virtual const char* name() = 0;
    // Subscribe to bus topics / register command handlers here.
    virtual void start(ServiceContext& ctx) = 0;
    virtual ~Service() = default;
};

}  // namespace totem
