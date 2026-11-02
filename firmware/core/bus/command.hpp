#pragma once

// Command types for ferrum::Bus request/response dispatch.
//
// Phase 0 scope: tier routing only. Rate limiting (429) and HMAC/nonce verification
// arrive in a later phase; the codes and fields exist here so callers need not change.

#include <cstdint>
#include <string>

#include "core/bus/value.hpp"

namespace ferrum {

// Capability tier. T3 is the highest: it must never auto-execute (see Bus::dispatch).
enum class Tier { T0, T1, T2, T3 };

struct Command {
    std::string action;
    Value args;
    Tier tier = Tier::T3;  // Fail closed: a forgotten tier must never be least-restrictive.
    uint32_t nonce = 0;    // Carried but not verified in Phase 0.
};

// Result codes.
//   0   ok
//   202 challenge required (T3: needs a physical confirmation that does not exist yet)
//   404 unknown action
//   429 rate-limited (defined, unused in Phase 0)
struct CommandResult {
    int code = 0;
    Value data;
};

}  // namespace ferrum
