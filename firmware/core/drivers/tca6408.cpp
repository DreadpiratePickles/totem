#include "core/drivers/tca6408.hpp"

namespace totem::drivers {

bool Tca6408::configureOutputs() {
    constexpr uint8_t kUsed = static_cast<uint8_t>(kLoraReset | kDispReset | kImuReset | kHapticEn | kGnssReset | kGnssExtint);
    // The latch powers up 0xFF. Write the idle pattern first so no pin drives
    // high when it becomes an output (haptic enable and GNSS EXTINT idle low).
    out_ = kIdle;
    if (!bus_.write8(kAddr, kRegOutput, out_)) return false;
    // 0 = output. Unused P6 and P7 stay inputs.
    const uint8_t config = static_cast<uint8_t>(~kUsed);
    return bus_.write8(kAddr, kRegConfig, config);
}

bool Tca6408::set(uint8_t mask, bool high) {
    out_ = high ? static_cast<uint8_t>(out_ | mask) : static_cast<uint8_t>(out_ & ~mask);
    return bus_.write8(kAddr, kRegOutput, out_);
}

}  // namespace totem::drivers
