#pragma once

// In-memory IScanSource for host tests and the simulator: no radio. inject*() enqueue
// observations; poll() delivers only those whose band is in the active mask and leaves
// the rest queued (a single radio physically hears only the tuned domain).

#include <cstdint>
#include <deque>
#include <vector>

#include "core/armory/scan_source.hpp"

namespace totem::armory {

class SimScanSource : public IScanSource {
public:
    void injectBle(const BleAdv& adv, uint64_t t_ms);
    void injectWifi(const WifiFrame& frame, uint64_t t_ms);
    void poll(std::vector<Observation>& out) override;
    void setActiveBands(uint8_t mask) override;

private:
    uint8_t activeMask_{0};
    std::deque<Observation> pending_;
};

}  // namespace totem::armory
