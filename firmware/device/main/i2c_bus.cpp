#include "i2c_bus.hpp"

namespace totem::device {

bool IdfI2cBus::write(uint8_t addr, uint8_t reg, const uint8_t* data, size_t len) {
    uint8_t buf[8];
    if (data == nullptr || len + 1 > sizeof(buf)) return false;
    buf[0] = reg;
    for (size_t i = 0; i < len; ++i) buf[i + 1] = data[i];
    return i2c_master_write_to_device(port_, addr, buf, len + 1, pdMS_TO_TICKS(50)) == ESP_OK;
}

bool IdfI2cBus::read(uint8_t addr, uint8_t reg, uint8_t* data, size_t len) {
    if (data == nullptr) return false;
    return i2c_master_write_read_device(port_, addr, &reg, 1, data, len, pdMS_TO_TICKS(50)) == ESP_OK;
}

}  // namespace totem::device
