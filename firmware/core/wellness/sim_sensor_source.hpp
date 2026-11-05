#pragma once

// In-memory ISensorSource for host tests and the simulator: no hardware. inject() enqueues
// samples; poll() drains them all in insertion order.

#include <cstdint>
#include <deque>
#include <vector>

#include "core/wellness/sensor_source.hpp"

namespace totem::wellness {

class SimSensorSource : public ISensorSource {
public:
    void inject(SensorChannel channel, int32_t value, uint64_t t_ms,
                SampleQuality quality = SampleQuality::Unknown);
    void poll(std::vector<SensorSample>& out) override;

private:
    std::deque<SensorSample> pending_;
};

}  // namespace totem::wellness
