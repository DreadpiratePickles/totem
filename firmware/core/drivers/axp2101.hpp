#pragma once

// AXP2101 register driver. Addresses are datasheet V1.4.
// DCDC4 is the 1.8 V rail. DCDC3 stops at 1.54 V and is left off.
// Switched rails: ALDO1 GNSS VCC, ALDO2 GNSS V_IO, ALDO3 NFC, ALDO4 SD-NAND,
// BLDO1 microphone, DCDC5 display. Fuel percent is the gauge byte at 0xA4.
// IRQ status is 0x48..0x4A and clears by writing 1.

#include <cstdint>

#include "core/drivers/register_bus.hpp"

namespace totem::drivers {

class Axp2101 {
public:
    static constexpr uint8_t kAddr = 0x34;
    static constexpr uint8_t kRegDcdcOn = 0x80;
    static constexpr uint8_t kRegLdoOn = 0x90;
    static constexpr uint8_t kRegDcdc1V = 0x82;
    static constexpr uint8_t kRegDcdc4V = 0x85;
    static constexpr uint8_t kRegDcdc5V = 0x86;
    static constexpr uint8_t kRegAldo1V = 0x92;
    static constexpr uint8_t kRegBatteryPct = 0xA4;
    static constexpr uint8_t kRegIrqStatus = 0x48;

    static constexpr uint8_t kDcdc1 = 1u << 0;
    static constexpr uint8_t kDcdc3 = 1u << 2;
    static constexpr uint8_t kDcdc4 = 1u << 3;
    static constexpr uint8_t kDcdc5 = 1u << 4;

    static constexpr uint8_t kAldo1 = 1u << 0;
    static constexpr uint8_t kAldo2 = 1u << 1;
    static constexpr uint8_t kAldo3 = 1u << 2;
    static constexpr uint8_t kAldo4 = 1u << 3;
    static constexpr uint8_t kBldo1 = 1u << 4;
    // GNSS VCC, GNSS V_IO, NFC, SD-NAND and the microphone.
    static constexpr uint8_t kSwitchedLdos = kAldo1 | kAldo2 | kAldo3 | kAldo4 | kBldo1;

    explicit Axp2101(RegisterBus& bus) : bus_(bus) {}

    // 1.80 V is code 0x64. 1.84 V, the top of the range, is code 0x66.
    static uint8_t dcdc4Code(int millivolts);
    static uint8_t aldoCode(int millivolts);
    static uint8_t dcdc5Code(int millivolts);

    // Read-modify-write. False, with nothing written, if the read fails or if it would turn DCDC1 off.
    bool setDcdcOn(uint8_t mask, bool on);
    bool setLdoOn(uint8_t mask, bool on);
    bool setDcdc4Millivolts(int millivolts);
    // Turns every switched rail (the LDOs above and DCDC5) off, sets the voltages, then turns on DCDC1
    // and DCDC4. A failure leaves the rails that could be reached off. False if any step failed.
    bool bringUpRails();
    bool batteryPercent(uint8_t& percent);
    bool readIrq(uint8_t status[3]);
    bool clearIrq(const uint8_t status[3]);

private:
    bool updateBits(uint8_t reg, uint8_t mask, uint8_t value);

    RegisterBus& bus_;
};

}  // namespace totem::drivers
