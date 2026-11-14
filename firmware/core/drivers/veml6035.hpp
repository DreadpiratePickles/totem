#pragma once

// VEML6035, I2C 0x29. ALS result is command 0x04, 16-bit little endian.
// brightnessFromLux() in the host policy turns the reading into a panel level.
//
// begin() writes ALS_CONF_0 (command 0x00) explicitly: SENS low (1/8), GAIN 0,
// DG 0, IT 100 ms, power on. Vishay doc 84889 rev 1.3 gives 0.1024 lx/count and
// a 6711 lx ceiling for that setting, which covers the policy's 1..2000 lx bands.
// The datasheet gives no reset value for command 0x00, so the driver never
// relies on power-on defaults. Wait one integration time (100 ms) before the
// first read.

#include <cstdint>

#include "core/drivers/register_bus.hpp"

namespace totem::drivers {

class Veml6035 {
public:
    static constexpr uint8_t kAddr = 0x29;
    static constexpr uint8_t kCmdAls = 0x04;
    static constexpr uint8_t kCmdConf0 = 0x00;
    static constexpr uint16_t kSensLow = 1u << 12;  // 0 = high sensitivity
    // GAIN (bit 10) = 0, DG (bit 11) = 0, ALS_IT (bits 9:6) = 0000 (100 ms), SD (bit 0) = 0.
    static constexpr uint16_t kConf0 = kSensLow;
    static constexpr float kLuxPerCount = 0.1024f;
    static constexpr int kIntegrationMs = 100;

    explicit Veml6035(RegisterBus& bus) : bus_(bus) {}

    // Powers the ALS on with kConf0. Returns false on a bus failure.
    bool begin();
    bool readAls(uint16_t& counts);
    // Valid only for the kConf0 setting that begin() writes.
    static float luxFromCounts(uint16_t counts);

private:
    RegisterBus& bus_;
};

}  // namespace totem::drivers
