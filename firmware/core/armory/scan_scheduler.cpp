#include "core/armory/scan_scheduler.hpp"

namespace totem::armory {

namespace {
constexpr uint8_t kBle = static_cast<uint8_t>(Band::Ble);
constexpr uint8_t kWifi = static_cast<uint8_t>(Band::Wifi24);
constexpr uint8_t kKnown = kBle | kWifi;
}  // namespace

void ScanScheduler::setNeededBands(uint8_t mask) {
    mask &= kKnown;  // ignore unknown bits
    if (mask == needed_) return;
    needed_ = mask;
    baselined_ = false;  // next step() re-establishes starting band + baseline
    active_ = false;
}

Band ScanScheduler::step(uint64_t now_ms) {
    if (needed_ == 0) {
        active_ = false;
        return current_;  // idle: last band, activeMask()==0
    }
    active_ = true;

    if (needed_ == kBle || needed_ == kWifi) {  // single band: pinned
        current_ = (needed_ == kBle) ? Band::Ble : Band::Wifi24;
        last_switch_ms_ = now_ms;
        baselined_ = true;
        return current_;
    }

    // Both bands: round-robin.
    if (!baselined_) {
        current_ = Band::Ble;  // deterministic starting band
        last_switch_ms_ = now_ms;
        baselined_ = true;
        return current_;
    }
    if (now_ms >= last_switch_ms_ && now_ms - last_switch_ms_ >= kDwellMs) {
        current_ = (current_ == Band::Ble) ? Band::Wifi24 : Band::Ble;
        last_switch_ms_ = now_ms;
    }
    return current_;
}

uint8_t ScanScheduler::activeMask() const {
    return active_ ? static_cast<uint8_t>(current_) : 0;
}

}  // namespace totem::armory
