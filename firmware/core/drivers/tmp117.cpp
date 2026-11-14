#include "core/drivers/tmp117.hpp"

namespace totem::drivers {

float Tmp117::celsiusFromRaw(int16_t raw) {
    return static_cast<float>(raw) / 128.f;
}

bool Tmp117::readCelsius(float& celsius) {
    uint8_t raw[2] = {};
    if (!bus_.read(addr_, kRegTemp, raw, 2)) return false;
    const int16_t value = static_cast<int16_t>((static_cast<uint16_t>(raw[0]) << 8) | raw[1]);
    celsius = celsiusFromRaw(value);
    return true;
}

}  // namespace totem::drivers
