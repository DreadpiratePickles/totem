#include "core/drivers/veml6035.hpp"

namespace totem::drivers {

bool Veml6035::begin() {
    const uint8_t conf[2] = {static_cast<uint8_t>(kConf0 & 0xFF), static_cast<uint8_t>(kConf0 >> 8)};
    return bus_.write(kAddr, kCmdConf0, conf, 2);
}

bool Veml6035::readAls(uint16_t& counts) {
    uint8_t raw[2] = {};
    if (!bus_.read(kAddr, kCmdAls, raw, 2)) return false;
    counts = static_cast<uint16_t>(raw[0] | (static_cast<uint16_t>(raw[1]) << 8));
    return true;
}

float Veml6035::luxFromCounts(uint16_t counts) {
    return static_cast<float>(counts) * kLuxPerCount;
}

}  // namespace totem::drivers
