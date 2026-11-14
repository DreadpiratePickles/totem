#pragma once

// Byte-register bus used by the on-board parts. The host tests supply a mock.
// The ESP-IDF image supplies an I2C or SPI master. Drivers never include IDF headers.

#include <cstddef>
#include <cstdint>

namespace totem::drivers {

class RegisterBus {
public:
    virtual ~RegisterBus() = default;
    virtual bool write(uint8_t addr, uint8_t reg, const uint8_t* data, size_t len) = 0;
    virtual bool read(uint8_t addr, uint8_t reg, uint8_t* data, size_t len) = 0;

    bool write8(uint8_t addr, uint8_t reg, uint8_t value) { return write(addr, reg, &value, 1); }
    bool read8(uint8_t addr, uint8_t reg, uint8_t& value) { return read(addr, reg, &value, 1); }
};

}  // namespace totem::drivers
