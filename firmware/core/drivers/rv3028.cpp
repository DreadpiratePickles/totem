#include "core/drivers/rv3028.hpp"

namespace totem::drivers {

uint8_t Rv3028::toBcd(int value) {
    return static_cast<uint8_t>(((value / 10) << 4) | (value % 10));
}

int Rv3028::fromBcd(uint8_t bcd) {
    return ((bcd >> 4) & 0x0F) * 10 + (bcd & 0x0F);
}

bool Rv3028::readTime(RtcTime& out) {
    uint8_t raw[7] = {};
    if (!bus_.read(kAddr, kRegSeconds, raw, 7)) return false;
    out.second = fromBcd(raw[0] & 0x7F);
    out.minute = fromBcd(raw[1] & 0x7F);
    out.hour = fromBcd(raw[2] & 0x3F);
    out.day = fromBcd(raw[4] & 0x3F);
    out.month = fromBcd(raw[5] & 0x1F);
    out.year = 2000 + fromBcd(raw[6]);
    return true;
}

bool Rv3028::writeTime(const RtcTime& time) {
    uint8_t raw[7] = {
        toBcd(time.second), toBcd(time.minute), toBcd(time.hour),
        0, toBcd(time.day), toBcd(time.month), toBcd(time.year - 2000),
    };
    return bus_.write(kAddr, kRegSeconds, raw, 7);
}

bool Rv3028::eventFlag(bool& set) {
    uint8_t status = 0;
    if (!bus_.read8(kAddr, kRegStatus, status)) return false;
    set = (status & kEvf) != 0;
    return true;
}

bool Rv3028::clearEventFlag() {
    uint8_t status = 0;
    if (!bus_.read8(kAddr, kRegStatus, status)) return false;
    status = static_cast<uint8_t>(status & ~kEvf);
    return bus_.write8(kAddr, kRegStatus, status);
}

}  // namespace totem::drivers
