#include "core/wellness/sim_sensor_source.hpp"

namespace totem::wellness {

void SimSensorSource::inject(SensorChannel channel, int32_t value, uint64_t t_ms,
                             SampleQuality quality) {
    pending_.push_back(SensorSample{channel, value, t_ms, quality});
}

void SimSensorSource::poll(std::vector<SensorSample>& out) {
    for (const auto& s : pending_) {
        out.push_back(s);
    }
    pending_.clear();
}

}  // namespace totem::wellness
