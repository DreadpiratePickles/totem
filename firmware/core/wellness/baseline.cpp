#include "core/wellness/baseline.hpp"

#include <cmath>

namespace totem::wellness {

void PersonalBaseline::Channel::feed(std::optional<int> v) {
    if (!v) return;
    if (!seeded) {
        value = static_cast<double>(*v);
        seeded = true;
    } else {
        value = kAlpha * static_cast<double>(*v) + (1.0 - kAlpha) * value;
    }
}

void PersonalBaseline::update(bool resting, std::optional<int> hr, std::optional<int> rmssd,
                              std::optional<int> skinTempC, std::optional<int> respiration) {
    if (!resting) return;
    hr_.feed(hr);
    hrv_.feed(rmssd);
    temp_.feed(skinTempC);
    resp_.feed(respiration);
    if (restingUpdates_ < kWarmup) ++restingUpdates_;
}

bool PersonalBaseline::ready() const { return restingUpdates_ >= kWarmup; }

int PersonalBaseline::get(const Channel& c) const {
    if (!ready() || !c.seeded) return kNotReady;
    return static_cast<int>(std::lround(c.value));
}

int PersonalBaseline::restingHr() const { return get(hr_); }
int PersonalBaseline::hrv() const { return get(hrv_); }
int PersonalBaseline::skinTempC() const { return get(temp_); }
int PersonalBaseline::respiration() const { return get(resp_); }

void PersonalBaseline::reset() {
    restingUpdates_ = 0;
    hr_ = {};
    hrv_ = {};
    temp_ = {};
    resp_ = {};
}

}  // namespace totem::wellness
