#pragma once

// VEML6035, I2C 0x29. ALS result is command 0x04, 16-bit little endian.
// brightnessFromLux() in the host policy turns the reading into a panel level.

#include <cstdint>

#include "core/drivers/register_bus.hpp"

namespace totem::drivers {

class Veml6035 {
public:
    static constexpr uint8_t kAddr = 0x29;
    static constexpr uint8_t kCmdAls = 0x04;

    explicit Veml6035(RegisterBus& bus) : bus_(bus) {}

    bool readAls(uint16_t& counts);
    // Datasheet resolution at gain 1 is about 0.0004 lx per count. The host
    // policy only needs a lux-scale number, so this uses that typical gain.
    static float luxFromCounts(uint16_t counts);

private:
    RegisterBus& bus_;
};

}  // namespace totem::drivers
