#include "i2c_bus.hpp"

#include "esp_log.h"

namespace totem::device {

IdfI2cBus::IdfI2cBus(int sda, int scl) {
    i2c_master_bus_config_t cfg = {};
    cfg.i2c_port = I2C_NUM_0;
    cfg.sda_io_num = static_cast<gpio_num_t>(sda);
    cfg.scl_io_num = static_cast<gpio_num_t>(scl);
    cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    cfg.glitch_ignore_cnt = 7;
    cfg.flags.enable_internal_pullup = true;
    const esp_err_t err = i2c_new_master_bus(&cfg, &bus_);
    if (err != ESP_OK) {
        ESP_LOGE("totem", "I2C bus: %s", esp_err_to_name(err));
        bus_ = nullptr;
    }
}

IdfI2cBus::~IdfI2cBus() {
    for (size_t i = 0; i < deviceCount_; ++i) i2c_master_bus_rm_device(devices_[i].handle);
    if (bus_ != nullptr) i2c_del_master_bus(bus_);
}

i2c_master_dev_handle_t IdfI2cBus::device(uint8_t addr) {
    for (size_t i = 0; i < deviceCount_; ++i) {
        if (devices_[i].addr == addr) return devices_[i].handle;
    }
    if (bus_ == nullptr || deviceCount_ == kMaxDevices) return nullptr;
    i2c_device_config_t cfg = {};
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = addr;
    cfg.scl_speed_hz = kSclHz;
    i2c_master_dev_handle_t handle = nullptr;
    if (i2c_master_bus_add_device(bus_, &cfg, &handle) != ESP_OK) return nullptr;
    devices_[deviceCount_++] = Device{addr, handle};
    return handle;
}

bool IdfI2cBus::write(uint8_t addr, uint8_t reg, const uint8_t* data, size_t len) {
    uint8_t buf[8];
    if (data == nullptr || len + 1 > sizeof(buf)) return false;
    const i2c_master_dev_handle_t dev = device(addr);
    if (dev == nullptr) return false;
    buf[0] = reg;
    for (size_t i = 0; i < len; ++i) buf[i + 1] = data[i];
    return i2c_master_transmit(dev, buf, len + 1, kTimeoutMs) == ESP_OK;
}

bool IdfI2cBus::read(uint8_t addr, uint8_t reg, uint8_t* data, size_t len) {
    if (data == nullptr || len == 0) return false;
    const i2c_master_dev_handle_t dev = device(addr);
    if (dev == nullptr) return false;
    return i2c_master_transmit_receive(dev, &reg, 1, data, len, kTimeoutMs) == ESP_OK;
}

}  // namespace totem::device
