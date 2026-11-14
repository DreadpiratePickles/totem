#include "core/drivers/tca6408.hpp"

namespace totem::drivers {

bool Tca6408::configureOutputs() {
    constexpr uint8_t kUsed = static_cast<uint8_t>(kLoraReset | kDispReset | kImuReset | kHapticEn | kGnssReset | kGnssExtint);
    // 0 = output. Unused P6 and P7 stay inputs.
    const uint8_t config = static_cast<uint8_t>(~kUsed);
    if (!bus_.write8(kAddr, kRegConfig, config)) return false;
    out_ = static_cast<uint8_t>(kLoraReset | kDispReset | kImuReset | kGnssReset);
    return bus_.write8(kAddr, kRegOutput, out_);
}

bool Tca6408::set(uint8_t mask, bool high) {
    out_ = high ? static_cast<uint8_t>(out_ | mask) : static_cast<uint8_t>(out_ & ~mask);
    return bus_.write8(kAddr, kRegOutput, out_);
}

}  // namespace totem::drivers
