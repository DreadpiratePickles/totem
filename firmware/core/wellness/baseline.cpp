#include "core/wellness/baseline.hpp"

#include <cmath>

namespace totem::wellness {

void PersonalBaseline::Channel::feed(std::optional<int> v) {
    if (!v) return;
    if (!seeded) {
        value = static_cast<double>(*v);
        variance = 0.0;
        seeded = true;
    } else {
        // West's incremental EWMA: the mean update below is algebraically identical to the old
        // value = kAlpha*x + (1-kAlpha)*value, so mean behaviour is unchanged. The variance is the
        // matching exponentially-weighted estimate (diff*incr = kAlpha*diff^2 >= 0, so it stays >= 0).
        const double x = static_cast<double>(*v);
        const double diff = x - value;
        const double incr = kAlpha * diff;
        value += incr;
        variance = (1.0 - kAlpha) * (variance + diff * incr);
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

double PersonalBaseline::sdGet(const Channel& c) const {
    if (!ready() || !c.seeded) return kNotReadySd;
    return std::sqrt(c.variance);
}

double PersonalBaseline::restingHrSd() const { return sdGet(hr_); }
double PersonalBaseline::hrvSd() const { return sdGet(hrv_); }
double PersonalBaseline::skinTempSd() const { return sdGet(temp_); }
double PersonalBaseline::respirationSd() const { return sdGet(resp_); }

void PersonalBaseline::reset() {
    restingUpdates_ = 0;
    hr_ = {};
    hrv_ = {};
    temp_ = {};
    resp_ = {};
}

}  // namespace totem::wellness
