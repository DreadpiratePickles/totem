#include "core/drivers/axp2101.hpp"

namespace totem::drivers {

uint8_t Axp2101::dcdc4Code(int millivolts) {
    if (millivolts < 500) millivolts = 500;
    if (millivolts > 1840) millivolts = 1840;
    if (millivolts <= 1200) return static_cast<uint8_t>((millivolts - 500) / 10);
    // 1.22 V is code 0x47. Each further step is 20 mV.
    return static_cast<uint8_t>(0x47 + (millivolts - 1220) / 20);
}

uint8_t Axp2101::aldoCode(int millivolts) {
    if (millivolts < 500) millivolts = 500;
    if (millivolts > 3500) millivolts = 3500;
    return static_cast<uint8_t>((millivolts - 500) / 100);
}

uint8_t Axp2101::dcdc5Code(int millivolts) {
    if (millivolts < 1400) millivolts = 1400;
    if (millivolts > 3700) millivolts = 3700;
    return static_cast<uint8_t>((millivolts - 1400) / 100);
}

bool Axp2101::setDcdcOn(uint8_t mask, bool on) {
    dcdcOn_ = on ? static_cast<uint8_t>(dcdcOn_ | mask) : static_cast<uint8_t>(dcdcOn_ & ~mask);
    return bus_.write8(kAddr, kRegDcdcOn, dcdcOn_);
}

bool Axp2101::setLdoOn(uint8_t mask, bool on) {
    ldoOn_ = on ? static_cast<uint8_t>(ldoOn_ | mask) : static_cast<uint8_t>(ldoOn_ & ~mask);
    return bus_.write8(kAddr, kRegLdoOn, ldoOn_);
}

bool Axp2101::setDcdc4Millivolts(int millivolts) {
    return bus_.write8(kAddr, kRegDcdc4V, dcdc4Code(millivolts));
}

bool Axp2101::bringUpRails() {
    // DCDC3 stays off. DCDC1 is 3.3 V. DCDC4 is 1.80 V. DCDC5 is the display at 3.3 V.
    if (!bus_.write8(kAddr, kRegDcdc1V, static_cast<uint8_t>((3300 - 1500) / 100))) return false;
    if (!setDcdc4Millivolts(1800)) return false;
    if (!bus_.write8(kAddr, kRegDcdc5V, dcdc5Code(3300))) return false;
    if (!setDcdcOn(static_cast<uint8_t>(kDcdc1 | kDcdc4), true)) return false;
    if (!setDcdcOn(kDcdc3, false)) return false;
    // ALDOs and the microphone LDO at 3.3 V. Display buck is switched separately.
    const uint8_t v33 = aldoCode(3300);
    if (!bus_.write8(kAddr, kRegAldo1V, v33)) return false;
    if (!bus_.write8(kAddr, static_cast<uint8_t>(kRegAldo1V + 1), v33)) return false;
    if (!bus_.write8(kAddr, static_cast<uint8_t>(kRegAldo1V + 2), v33)) return false;
    if (!bus_.write8(kAddr, static_cast<uint8_t>(kRegAldo1V + 3), v33)) return false;
    if (!bus_.write8(kAddr, static_cast<uint8_t>(kRegAldo1V + 4), v33)) return false;
    return setLdoOn(static_cast<uint8_t>(kAldo1 | kAldo2 | kAldo3 | kAldo4 | kBldo1), true);
}

bool Axp2101::batteryPercent(uint8_t& percent) {
    return bus_.read8(kAddr, kRegBatteryPct, percent);
}

bool Axp2101::readIrq(uint8_t status[3]) {
    return bus_.read(kAddr, kRegIrqStatus, status, 3);
}

bool Axp2101::clearIrq(const uint8_t status[3]) {
    return bus_.write(kAddr, kRegIrqStatus, status, 3);
}

}  // namespace totem::drivers
