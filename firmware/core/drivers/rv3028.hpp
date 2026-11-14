#pragma once

// RV-3028-C7. Time is BCD at 0x00..0x06. Status 0x0E bit 1 is the EVI flag
// (case tamper). CLKOUT is enabled by clearing the FD field disable code.
// The 32.768 kHz wave is the default frequency when CLKOUT is on.

#include <cstdint>

#include "core/drivers/register_bus.hpp"

namespace totem::drivers {

struct RtcTime {
    int second = 0;
    int minute = 0;
    int hour = 0;
    int day = 1;
    int month = 1;
    int year = 2000;  // full year
};

class Rv3028 {
public:
    static constexpr uint8_t kAddr = 0x52;
    static constexpr uint8_t kRegSeconds = 0x00;
    static constexpr uint8_t kRegStatus = 0x0E;
    static constexpr uint8_t kEvf = 1u << 1;

    explicit Rv3028(RegisterBus& bus) : bus_(bus) {}

    bool readTime(RtcTime& out);
    bool writeTime(const RtcTime& time);
    bool eventFlag(bool& set);
    bool clearEventFlag();

    static uint8_t toBcd(int value);
    static int fromBcd(uint8_t bcd);

private:
    RegisterBus& bus_;
};

}  // namespace totem::drivers
