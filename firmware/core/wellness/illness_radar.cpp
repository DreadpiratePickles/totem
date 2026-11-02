#include "core/wellness/illness_radar.hpp"

#include <algorithm>
#include <cmath>

namespace totem::wellness {

namespace {

// Linear ramp: 0 at x<=0, 1 at x>=full, clamped to [0,1].
double ramp(double x, double full) {
    if (!(x > 0.0)) return 0.0;
    return std::min(1.0, x / full);
}

// Adverse-up delta contribution; 0 if either side is invalid.
double upContribution(int baseline, int live, double full) {
    if (baseline == PersonalBaseline::kNotReady || live < 0) return 0.0;
    return ramp(static_cast<double>(live - baseline), full);
}

}  // namespace

void IllnessRadar::update(const PersonalBaseline& baseline, int hr, int rmssd, int skinTempC,
                          int respiration) {
    if (!baseline.ready()) {
        score_ = 0;
        return;
    }

    const double cHr = upContribution(baseline.restingHr(), hr, 10.0);
    const double cTemp = upContribution(baseline.skinTempC(), skinTempC, 60.0);
    const double cResp = upContribution(baseline.respiration(), respiration, 6.0);

    double cHrv = 0.0;
    const int baseHrv = baseline.hrv();
    if (baseHrv != PersonalBaseline::kNotReady && baseHrv > 0 && rmssd >= 0) {
        const double drop = static_cast<double>(baseHrv - rmssd) / static_cast<double>(baseHrv);
        cHrv = ramp(drop, 0.40);
    }

    const double mean =
        kWeightHr * cHr + kWeightHrv * cHrv + kWeightTemp * cTemp + kWeightResp * cResp;
    score_ = std::clamp(static_cast<int>(std::lround(100.0 * mean)), 0, 100);
}

IllnessState IllnessRadar::state() const {
    if (score_ >= kElevatedScore) return IllnessState::Elevated;
    if (score_ >= kWatchScore) return IllnessState::Watch;
    return IllnessState::Normal;
}

}  // namespace totem::wellness
