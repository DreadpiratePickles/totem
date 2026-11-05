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

// Where a command came from. External = received over a link (e.g. mesh frame) and is the least
// trusted; via plain Bus::dispatch it can never run a >= T2 action. Local = originated on-device.
// Confirmed is only a LABEL on a command re-dispatched after a crown-hold confirmation -- it carries
// NO authority by itself: plain dispatch() never honors it (a forged Source::Confirmed runs
// nothing). The authority to run a confirmed command is a ferrum::ConfirmTicket passed to
// Bus::dispatchConfirmed, minted only by SecurityService. Appended last so Local/External keep 0/1.
enum class Source : uint8_t { Local, External, Confirmed };

struct Command {
    std::string action;
    Value args;
    Tier tier = Tier::T3;  // Fail closed: a forgotten tier must never be least-restrictive.
    uint32_t nonce = 0;    // Carried but not verified in Phase 0.
    Source source = Source::External;  // Fail closed: untagged commands are least trusted.
};

// Result codes.
//   0   ok
//   202 challenge required (a T3 command via plain dispatch(): needs a ConfirmTicket / crown-hold)
//   403 refused: externally-sourced command for a privileged (>= T2) action
//   404 unknown action
//   429 rate-limited (defined, unused in Phase 0)
struct CommandResult {
    int code = 0;
    Value data;
};

}  // namespace ferrum
