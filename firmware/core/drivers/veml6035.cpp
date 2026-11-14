#include "core/drivers/veml6035.hpp"

namespace totem::drivers {

bool Veml6035::readAls(uint16_t& counts) {
    uint8_t raw[2] = {};
    if (!bus_.read(kAddr, kCmdAls, raw, 2)) return false;
    counts = static_cast<uint16_t>(raw[0] | (static_cast<uint16_t>(raw[1]) << 8));
    return true;
}

float Veml6035::luxFromCounts(uint16_t counts) {
    return static_cast<float>(counts) * 0.0004f;
}

}  // namespace totem::drivers
