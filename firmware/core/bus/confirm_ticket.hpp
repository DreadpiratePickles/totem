#pragma once

// ferrum::ConfirmTicket - a one-shot, move-only capability proving that a command was physically
// confirmed via the crown-hold latch.
//
// Security: a Command is plain data and can be forged (a wire decoder filling a field, a memory
// bug). The "confirmed" authority is therefore NOT a Command field but this distinct type, which
// cannot be default-constructed, copied, or produced from wire data. Only SecurityService (the sole
// latch owner) can mint one, and only Bus::dispatchConfirmed consumes it. Plain Bus::dispatch never
// runs a confirmed command, so forging Source::Confirmed on a Command achieves nothing
// (T3 -> 202, privileged non-Local -> 403).

namespace totem {
class SecurityService;  // the sole authorized minter (friended below)
}

namespace ferrum {

class ConfirmTicket {
public:
    ConfirmTicket(ConfirmTicket&&) noexcept = default;
    ConfirmTicket& operator=(ConfirmTicket&&) noexcept = default;
    ConfirmTicket(const ConfirmTicket&) = delete;
    ConfirmTicket& operator=(const ConfirmTicket&) = delete;

private:
    ConfirmTicket() = default;
    friend class ::totem::SecurityService;
};

}  // namespace ferrum
