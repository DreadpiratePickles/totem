#pragma once

// TCA6408A at 0x20 (ADDR pin low). Configuration bit 1 means input.
// Outputs used on this board: P0 LoRa reset, P1 display reset, P2 IMU reset,
// P3 haptic enable, P4 GNSS reset, P5 GNSS EXTINT. Resets idle high. Haptic
// enable idles low so the DRV2605L stays in shutdown.

#include <cstdint>

#include "core/drivers/register_bus.hpp"

namespace totem::drivers {

class Tca6408 {
public:
    static constexpr uint8_t kAddr = 0x20;
    static constexpr uint8_t kRegOutput = 0x01;
    static constexpr uint8_t kRegConfig = 0x03;

    static constexpr uint8_t kLoraReset = 1u << 0;
    static constexpr uint8_t kDispReset = 1u << 1;
    static constexpr uint8_t kImuReset = 1u << 2;
    static constexpr uint8_t kHapticEn = 1u << 3;
    static constexpr uint8_t kGnssReset = 1u << 4;
    static constexpr uint8_t kGnssExtint = 1u << 5;
    // Resets released (high); haptic enable and GNSS EXTINT low.
    static constexpr uint8_t kIdle = kLoraReset | kDispReset | kImuReset | kGnssReset;

    explicit Tca6408(RegisterBus& bus) : bus_(bus) {}

    bool configureOutputs();
    bool set(uint8_t mask, bool high);
    uint8_t outputs() const { return out_; }

private:
    RegisterBus& bus_;
    uint8_t out_ = kIdle;
};

}  // namespace totem::drivers
