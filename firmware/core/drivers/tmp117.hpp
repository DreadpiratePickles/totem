#pragma once

// TMP117. Temperature result is register 0x00, 1/128 degree C per LSB.
// Skin sensor is address 0x48 (ADD0 grounded). Ambient is 0x49 (ADD0 high).

#include <cstdint>

#include "core/drivers/register_bus.hpp"

namespace totem::drivers {

class Tmp117 {
public:
    static constexpr uint8_t kAddrSkin = 0x48;
    static constexpr uint8_t kAddrAmbient = 0x49;
    static constexpr uint8_t kRegTemp = 0x00;

    Tmp117(RegisterBus& bus, uint8_t addr) : bus_(bus), addr_(addr) {}

    bool readCelsius(float& celsius);
    static float celsiusFromRaw(int16_t raw);

private:
    RegisterBus& bus_;
    uint8_t addr_;
};

}  // namespace totem::drivers
