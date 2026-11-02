#include "core/armory/sim_scan_source.hpp"

#include <utility>

namespace totem::armory {

void SimScanSource::injectBle(const BleAdv& adv, uint64_t t_ms) {
    pending_.push_back(Observation{Band::Ble, t_ms, adv});
}

void SimScanSource::injectWifi(const WifiFrame& frame, uint64_t t_ms) {
    pending_.push_back(Observation{Band::Wifi24, t_ms, frame});
}

void SimScanSource::setActiveBands(uint8_t mask) { activeMask_ = mask; }

void SimScanSource::poll(std::vector<Observation>& out) {
    // Deliver (and drain) only active-band observations in FIFO order; keep the rest queued.
    std::deque<Observation> kept;
    for (auto& o : pending_) {
        if ((activeMask_ & static_cast<uint8_t>(o.band)) != 0) {
            out.push_back(std::move(o));
        } else {
            kept.push_back(std::move(o));
        }
    }
    pending_.swap(kept);
}

}  // namespace totem::armory
