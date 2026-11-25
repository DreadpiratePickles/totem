#pragma once

#include "core/drivers/register_bus.hpp"

#include "driver/i2c_master.h"

namespace totem::device {

// RegisterBus over the ESP-IDF I2C master driver. Device handles are created on first use of an
// address and kept: adding one allocates, so it must not happen per transfer. Not thread-safe; one
// task owns the bus.
class IdfI2cBus : public drivers::RegisterBus {
public:
    static constexpr uint32_t kSclHz = 400000;
    static constexpr int kTimeoutMs = 50;

    IdfI2cBus(int sda, int scl);
    ~IdfI2cBus() override;
    IdfI2cBus(const IdfI2cBus&) = delete;
    IdfI2cBus& operator=(const IdfI2cBus&) = delete;

    bool ok() const { return bus_ != nullptr; }
    bool write(uint8_t addr, uint8_t reg, const uint8_t* data, size_t len) override;
    bool read(uint8_t addr, uint8_t reg, uint8_t* data, size_t len) override;

private:
    // Every I2C part on the Rev C board, with room to spare.
    static constexpr size_t kMaxDevices = 8;
    struct Device {
        uint8_t addr;
        i2c_master_dev_handle_t handle;
    };
    i2c_master_dev_handle_t device(uint8_t addr);

    i2c_master_bus_handle_t bus_ = nullptr;
    Device devices_[kMaxDevices] = {};
    size_t deviceCount_ = 0;
};

}  // namespace totem::device
