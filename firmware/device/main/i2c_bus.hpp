#pragma once

#include "core/drivers/register_bus.hpp"

#include "driver/i2c.h"

namespace totem::device {

class IdfI2cBus : public drivers::RegisterBus {
public:
    explicit IdfI2cBus(i2c_port_t port) : port_(port) {}
    bool write(uint8_t addr, uint8_t reg, const uint8_t* data, size_t len) override;
    bool read(uint8_t addr, uint8_t reg, uint8_t* data, size_t len) override;

private:
    i2c_port_t port_;
};

}  // namespace totem::device
