#include "core/wellness/readiness.hpp"

#include <algorithm>
#include <cmath>

namespace totem::wellness {

namespace {
double clamp100(double v) { return std::clamp(v, 0.0, 100.0); }
}  // namespace

int ReadinessScore::compute(const PersonalBaseline& baseline, int restingHr, int rmssd,
                            int skinTempC) const {
    if (!baseline.ready()) return kWarmingUp;
    const int bHr = baseline.restingHr();
    const int bHrv = baseline.hrv();
    const int bTemp = baseline.skinTempC();
    if (bHr == PersonalBaseline::kNotReady || bHrv == PersonalBaseline::kNotReady ||
        bTemp == PersonalBaseline::kNotReady)
        return kWarmingUp;

    const double hrvScore = clamp100(50.0 + (static_cast<double>(rmssd) - bHrv) * kHrvGain);
    const double hrScore = clamp100(50.0 - (static_cast<double>(restingHr) - bHr) * kHrGain);
    const double tempScore =
        clamp100(100.0 - std::fabs(static_cast<double>(skinTempC) - bTemp) * kTempGain);

    const double total = kHrvWeight * hrvScore + kHrWeight * hrScore + kTempWeight * tempScore;
    return static_cast<int>(std::lround(clamp100(total)));
}

}  // namespace totem::wellness
